#include <rp6502.h>
#include <string.h>
#include "effects.h"
#include "instruments.h"
#include "opl.h"
#include "sequencer.h"

enum {
    FX_ARP = 0x01, FX_GEN = 0x02, FX_PORTA = 0x04, FX_SLIDE = 0x08,
    FX_VIB = 0x10, FX_TREM = 0x20, FX_CUT = 0x40, FX_ECHO = 0x80,
};
// The ninth, as there are eight bits: a period of 0 is off
#define RETRIG_OFF(v) ((v)->retrig_period = 0)

Voice voices[9];

static uint16_t lfo_unit;   // An LFO's phase per frame at rate 1: 128 frames a turn at 150 BPM
static uint8_t slide_unit;  // A slide's 8.8 volume per frame at speed 1: 32 rows for all of it

// Ticks. 3=1 row, 7=2 rows, B=4 rows (1 beat), F=16 rows (1 bar)
static const uint8_t arp_tick_lut[16] = {
    1, 2, 3, 6, 9, 12, 15, 12, 18, 21, 24, 24, 36, 54, 72, 96
};

static const uint8_t scale_intervals[8][16] = {
    {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15},       // 0: Chromatic
    {0,2,4,5,7,9,11,12,14,16,17,19,21,23,24,26},   // 1: Major
    {0,2,3,5,7,8,10,12,14,15,17,19,20,22,24,26},   // 2: Minor
    {0,2,4,7,9,12,14,16,19,21,24,26,28,31,33,36},  // 3: Maj Pentatonic
    {0,3,5,7,10,12,15,17,19,22,24,27,29,31,34,36}, // 4: Min Pentatonic
    {0,2,4,6,8,10,12,14,16,18,20,22,24,26,28,30},  // 5: Whole Tone
    {0,2,3,5,6,8,9,11,12,14,15,17,18,20,21,23},    // 6: Diminished
    {0,7,12,19,24,31,36,43,48,55,60,67,72,79,84,91} // 7: 5ths & Octaves
};

// Styles 2 to A take four steps, C to E six
static const uint8_t arp_chords[9][4] = {
    {0,4,7,12}, // 2: Major
    {0,3,7,12}, // 3: Minor
    {0,4,7,11}, // 4: Maj7
    {0,3,7,10}, // 5: Min7
    {0,5,7,12}, // 6: Sus4
    {0,2,7,12}, // 7: Sus2
    {0,3,6,9},  // 8: Dim
    {0,4,8,12}, // 9: Aug
    {0,7,12,12} // A: Power
};
static const uint8_t arp_strums[3][6] = {
    {0,4,7,12,16,19}, // C: Guitar major
    {0,3,7,12,15,19}, // D: Guitar minor
    {0,0,4,7,11,14}   // E: Guitar major 9th
};

static const int8_t sine[64] = {
    0, 6, 12, 19, 24, 30, 36, 41, 45, 49, 53, 56, 59, 61, 63, 64,
    64, 64, 63, 61, 59, 56, 53, 49, 45, 41, 36, 30, 24, 19, 12, 6,
    0, -6, -12, -19, -24, -30, -36, -41, -45, -49, -53, -56, -59, -61, -63, -64,
    -64, -64, -63, -61, -59, -56, -53, -49, -45, -41, -36, -30, -24, -19, -12, -6
};

void fx_tempo(void) {
    lfo_unit = (uint16_t)(512UL * seq.bpm / TICK_UNITS);
    slide_unit = (uint8_t)(84U * seq.bpm / TICK_UNITS);
}

static uint8_t arp_offset(const Voice* v) {
    uint8_t s = v->step_style, i = v->step_index;
    if (s >= 2 && s <= 10) return arp_chords[s - 2][i & 3];
    if (s >= 12 && s <= 14) return arp_strums[s - 12][i];
    bool up;
    switch (s) {
        case 0:  up = i & 1; break;                     // Up
        case 1:  up = !(i & 1); break;                  // Down
        case 11: up = (i & 3) == 1 || (i & 3) == 2; break; // Up, up, down
        default: up = i & 2; break;                     // Double
    }
    return up ? v->step_depth : 0;
}

static uint8_t random8(void) {
    static uint16_t r = 0xACE1;
    r ^= r << 7;
    r ^= r >> 9;
    r ^= r << 8;
    return r >> 8;
}

// -64 to 64, from 0 up. Sine, triangle, square
static int8_t lfo(uint8_t wave, uint8_t p) {
    if (wave == 0) return sine[p >> 2];
    if (wave == 2) return p < 128 ? 64 : -64;
    p += 64;
    return p < 128 ? (int8_t)(p - 64) : (int8_t)(192 - p);
}

// How many periods ended with this frame
static uint8_t due(uint16_t* timer, uint16_t period) {
    uint8_t n = 0;
    *timer += seq.bpm;
    while (*timer >= period) {
        *timer -= period;
        n++;
    }
    return n;
}

// A timer that starts with the row. A row may be a part of a frame old when it's
// struck, and the frame's own tick is still to come
static uint16_t row_start(void) {
    return seq.clock - seq.bpm;
}

static uint8_t clamp_note(uint8_t note, uint8_t up) {
    return up > 127 - note ? 127 : note + up;
}

static int16_t fine_now(const Voice* v) {
    int16_t fine = v->detune;
    if (v->on & FX_VIB) fine += lfo(v->vib_wave, v->vib_phase >> 8) * (int16_t)v->vib_depth / 16;
    return fine;
}

static uint8_t volume_now(const Voice* v) {
    int16_t vol = v->vol >> 8;
    if (v->on & FX_TREM) vol += lfo(v->trem_wave, v->trem_phase >> 8) * (int16_t)v->trem_depth / 32;
    return vol < 0 ? 0 : vol > 63 ? 63 : (uint8_t)vol;
}

static void strike(uint8_t ch) {
    Voice* v = &voices[ch];
    uint8_t vol = volume_now(v);
    OPL_NoteOff(ch);
    OPL_SetPatch(ch, &user_bank[v->inst], vol);
    OPL_NoteOn(ch, v->sound, fine_now(v));
    ch_peaks[ch] = vol;
    v->strikes++;
}

static void stop_effects(Voice* v) {
    v->on = 0;
    RETRIG_OFF(v);
}

void fx_reset(uint8_t ch) {
    stop_effects(&voices[ch]);
    voices[ch].last_effect = 0;
}

// Sets an effect up. True if it strikes the note itself
static bool arm(uint8_t ch, uint16_t eff, bool has_note) {
    Voice* v = &voices[ch];
    uint8_t s = (eff >> 8) & 0x0F;
    uint8_t d = (eff >> 4) & 0x0F;
    uint8_t t = eff & 0x0F;

    switch (eff >> 12) {
        case 0x1: // Arpeggio
        case 0xA: // Generator
            v->on = (v->on & ~(FX_ARP | FX_GEN | FX_PORTA | FX_VIB)) | ((eff >> 12) == 1 ? FX_ARP : FX_GEN);
            v->step_style = s;
            v->step_depth = d;
            v->step_index = 0;
            v->step_period = (uint16_t)arp_tick_lut[t] * TICK_UNITS;
            v->step_timer = row_start();
            break;

        case 0x2: // Portamento
            v->on = (v->on & ~(FX_ARP | FX_GEN | FX_VIB)) | FX_PORTA;
            v->porta_period = (uint16_t)(d ? d : 1) * TICK_UNITS;
            v->porta_timer = row_start();
            if (t == 0) t = 12;
            switch (s & 3) {
                case 0: v->porta_target = 127; break;
                case 1: v->porta_target = 12; break;
                case 2: v->porta_target = clamp_note(v->note, t); break;
                case 3: v->porta_target = v->note > t + 12 ? v->note - t : 12; break;
            }
            break;

        case 0x3: // Volume slide
            v->slide_speed = d ? d : 1;
            if (s == 0 && t == 0) t = 15;
            v->slide_target = (uint16_t)(t * 63 / 15) << 8;
            // Up doesn't go down, nor down up
            if ((s == 0 && v->vol >= v->slide_target) || (s == 1 && v->vol <= v->slide_target)) v->on &= ~FX_SLIDE;
            else v->on |= FX_SLIDE;
            break;

        case 0x4: // Vibrato
            v->on = (v->on & ~(FX_ARP | FX_PORTA)) | FX_VIB;
            v->vib_rate = s ? s : 4;
            v->vib_depth = d ? d : 2;
            v->vib_wave = t % 3;
            v->vib_phase = 0;
            break;

        case 0x5: // Note cut
            v->on |= FX_CUT;
            v->cut_period = (uint16_t)(t ? t : 1) * TICK_UNITS;
            v->cut_timer = row_start();
            break;

        case 0x6: // Echo
            v->on |= FX_ECHO;
            v->echo_vol = s * 63 / 15;
            v->echo_period = (uint16_t)(d ? d : 3) * TICK_UNITS;
            v->echo_timer = row_start();
            v->echo_shift = t;
            break;

        case 0x7: // Retrigger
            v->retrig_period = (uint16_t)(t ? t : 3) * TICK_UNITS;
            v->retrig_timer = row_start();
            break;

        case 0x8: // Tremolo
            v->on |= FX_TREM;
            v->trem_rate = s;
            v->trem_depth = d;
            v->trem_wave = t % 3;
            v->trem_phase = 0;
            break;

        case 0x9: // Fine pitch
            v->on &= ~(FX_ARP | FX_GEN);
            v->detune = (int8_t)(eff & 0xFF);
            v->sound = v->note;
            return true;

        case 0xF: // Stop
            stop_effects(v);
            if (!has_note) {
                // What sounds on goes back to its own pitch and volume
                OPL_SetPitch(ch, v->sound, v->detune);
                if (OPL_IsKeyOn(ch)) OPL_SetVolume(ch, v->vol >> 8);
            }
            break;
    }
    return false;
}

void fx_row(uint8_t ch, const PatternCell* cell) {
    Voice* v = &voices[ch];
    uint16_t eff = cell->effect;
    bool has_note = cell->note != 0 && cell->note != 255;
    bool hit = has_note;

    if (cell->note == 255) {
        OPL_NoteOff(ch);
        stop_effects(v);
    } else if (has_note) {
        if (eff >> 12 == 0) stop_effects(v);
        // These belong to the note that was there. The others go on with the new one
        v->on &= ~(FX_CUT | FX_ECHO | FX_SLIDE | FX_PORTA);
        v->note = v->sound = cell->note;
        v->inst = cell->inst;
        v->vol = (uint16_t)(cell->vol > 63 ? 63 : cell->vol) << 8;
        v->detune = 0;
        v->step_index = 0;
        v->step_timer = v->retrig_timer = row_start();
    }

    // The same command on the next row goes on, unless there's a note for it to start again with
    if (has_note || eff != v->last_effect) hit |= arm(ch, eff, cell->note != 0);
    v->last_effect = eff;

    if (hit) {
        if (v->on & FX_ARP) v->sound = clamp_note(v->note, arp_offset(v));
        strike(ch);
    }
}

void fx_tick(uint8_t ch) {
    Voice* v = &voices[ch];
    if (!v->on && !v->retrig_period) return;

    bool hit = false;
    bool level = v->on & (FX_TREM | FX_SLIDE); // A slide's last step counts too

    if (v->on & FX_CUT && due(&v->cut_timer, v->cut_period)) {
        OPL_NoteOff(ch);
        stop_effects(v);
        ch_peaks[ch] = 0;
        return;
    }

    if (v->on & FX_SLIDE) {
        uint16_t step = (uint16_t)v->slide_speed * slide_unit;
        if (v->vol < v->slide_target) {
            v->vol += step;
            if (v->vol >= v->slide_target) { v->vol = v->slide_target; v->on &= ~FX_SLIDE; }
        } else if (v->vol - v->slide_target > step) {
            v->vol -= step;
        } else {
            v->vol = v->slide_target;
            v->on &= ~FX_SLIDE;
        }
    }

    if (v->on & (FX_ARP | FX_GEN)) {
        uint8_t n = due(&v->step_timer, v->step_period);
        if (n) {
            uint8_t up;
            if (v->on & FX_ARP) {
                uint8_t turn = v->step_style >= 12 && v->step_style <= 14 ? 6 : 4;
                v->step_index += n;
                while (v->step_index >= turn) v->step_index -= turn;
                up = arp_offset(v);
            } else {
                up = scale_intervals[v->step_style & 7][random8() % (v->step_depth + 1)];
            }
            v->sound = clamp_note(v->note, up);
            hit = true;
        }
    }

    if (v->retrig_period && due(&v->retrig_timer, v->retrig_period)) hit = true;

    if (v->on & FX_ECHO && due(&v->echo_timer, v->echo_period)) {
        if (v->echo_vol) {
            v->vol = (uint16_t)v->echo_vol << 8;
            v->sound = clamp_note(v->note, v->echo_shift);
            v->echo_vol = v->echo_vol > 8 ? v->echo_vol - 8 : 0; // 6 dB
            hit = true;
        } else {
            v->on &= ~FX_ECHO;
        }
    }

    if (v->on & FX_PORTA) {
        uint8_t n = due(&v->porta_timer, v->porta_period);
        while (n--) {
            if (v->note < v->porta_target) v->note++;
            else if (v->note > v->porta_target) v->note--;
            else v->on &= ~FX_PORTA;
            v->sound = v->note;
            OPL_SetPitch(ch, v->sound, v->detune);
        }
    }

    if (v->on & FX_TREM) v->trem_phase += v->trem_rate * lfo_unit;
    if (v->on & FX_VIB) v->vib_phase += v->vib_rate * lfo_unit;

    if (hit) {
        strike(ch);
        return;
    }
    if (v->on & FX_VIB) OPL_SetPitch(ch, v->sound, fine_now(v));
    if (level) {
        uint8_t vol = volume_now(v);
        OPL_SetVolume(ch, vol);
        if (OPL_IsKeyOn(ch)) ch_peaks[ch] = vol;
    }
}

void fx_live(uint8_t ch, uint8_t note, uint8_t inst, uint8_t vol, int8_t detune, uint8_t vibrato) {
    Voice* v = &voices[ch];
    fx_reset(ch);
    v->note = v->sound = note;
    v->inst = inst;
    v->vol = (uint16_t)vol << 8;
    v->detune = detune;
    fx_live_vibrato(ch, vibrato);
    strike(ch);
}

void fx_live_vibrato(uint8_t ch, uint8_t depth) {
    Voice* v = &voices[ch];
    if (!depth) {
        v->on &= ~FX_VIB;
        OPL_SetPitch(ch, v->sound, v->detune);
        return;
    }
    if (!(v->on & FX_VIB)) {
        v->on |= FX_VIB;
        v->vib_phase = 0;
        v->vib_wave = 0;
        v->vib_rate = 4;
    }
    v->vib_depth = depth;
}

void fx_live_bend(uint8_t ch, int8_t detune) {
    voices[ch].detune = detune;
    OPL_SetPitch(ch, voices[ch].sound, fine_now(&voices[ch]));
}
