#include <rp6502.h>
#include "opl.h"
#include "constants.h"
#include "export.h"

const uint8_t opl_mod_offsets[9] = {0x00,0x01,0x02,0x08,0x09,0x0A,0x10,0x11,0x12};
const uint8_t opl_car_offsets[9] = {0x03,0x04,0x05,0x0B,0x0C,0x0D,0x13,0x14,0x15};

// F-Numbers of an octave at 3.58 MHz, and the C above for interpolating
static const uint16_t fnum_table[13] = {
    345, 365, 387, 410, 435, 460, 488, 517, 547, 580, 615, 651, 690
};

// What the chip's registers hold, so that only changes are sent
static uint8_t shadow[256];
static uint8_t shadow_ksl_c[9]; // Key Scale Level shares the carrier's register with the volume
static const OPL_Patch* loaded[9]; // The patch each channel has, if it's still as it was

static bool holding;            // Key-ons wait, so that a row's notes start as one
static uint8_t held[9];

void OPL_Write(uint8_t reg, uint8_t data) {
    if (is_exporting) {
        // Key-on and key-off always go in the file, for the sake of a retrigger
        if (shadow[reg] == data && (reg < 0xB0 || reg > 0xB8)) return;
        shadow[reg] = data;
        export_write(reg, data);
        return;
    }
    if (shadow[reg] == data) return;
    shadow[reg] = data;
    RIA.addr1 = OPL_ADDR + reg;
    RIA.rw1 = data;
}

static void write_force(uint8_t reg, uint8_t data) {
    shadow[reg] = ~data;
    OPL_Write(reg, data);
}

void OPL_ForgetPatches(void) {
    for (uint8_t i = 0; i < 9; i++) loaded[i] = 0;
}

void OPL_Init(void) {
    OPL_ForgetPatches();
    for (uint8_t i = 0; i < 9; i++) write_force(0xB0 + i, 0);
    for (uint8_t i = 0x01; i <= 0xF5; i++) write_force(i, 0);
    OPL_Write(0x01, 0x20); // Enable Waveform Select
}

void OPL_Clear(void) {
    OPL_ForgetPatches();
    for (uint8_t i = 0x01; i <= 0xF5; i++) OPL_Write(i, 0);
}

static uint16_t note_to_freq(uint8_t note, int16_t fine) {
    // Whole semitones move the note, and the rest is between two F-Numbers
    int16_t n = note + (fine >> 5);
    uint8_t part = fine & 31;
    if (n < 12) { n = 12; part = 0; }
    if (n > 127) { n = 127; part = 0; }

    uint8_t semi = (uint8_t)n - 12;
    uint8_t block = 0;
    while (semi >= 12) { semi -= 12; block++; }
    if (block > 7) block = 7;

    uint16_t fnum = fnum_table[semi];
    if (part) fnum += (uint8_t)(fnum_table[semi + 1] - fnum) * (uint16_t)part >> 5;
    return ((uint16_t)block << 10) | fnum;
}

void OPL_SetPitch(uint8_t channel, uint8_t midi_note, int16_t fine) {
    uint16_t freq = note_to_freq(midi_note, fine);
    OPL_Write(0xA0 + channel, freq & 0xFF);
    OPL_Write(0xB0 + channel, (shadow[0xB0 + channel] & 0x20) | (freq >> 8));
}

void OPL_NoteOn(uint8_t channel, uint8_t midi_note, int16_t fine) {
    uint16_t freq = note_to_freq(midi_note, fine);
    OPL_Write(0xA0 + channel, freq & 0xFF);
    uint8_t on = 0x20 | (freq >> 8);
    if (holding) held[channel] = on;
    else OPL_Write(0xB0 + channel, on);
}

void OPL_HoldKeys(void) {
    holding = true;
}

void OPL_ReleaseKeys(void) {
    holding = false;
    for (uint8_t i = 0; i < 9; i++) {
        if (held[i]) OPL_Write(0xB0 + i, held[i]);
        held[i] = 0;
    }
}

void OPL_NoteOff(uint8_t channel) {
    // The pitch stays, for the release
    OPL_Write(0xB0 + channel, shadow[0xB0 + channel] & 0x1F);
}

bool OPL_IsKeyOn(uint8_t channel) {
    return shadow[0xB0 + channel] & 0x20;
}

void OPL_SetVolume(uint8_t channel, uint8_t volume) {
    OPL_Write(0x40 + opl_car_offsets[channel], shadow_ksl_c[channel] | (63 - volume));
}

void OPL_SetPatch(uint8_t channel, const OPL_Patch* p, uint8_t volume) {
    uint8_t m = opl_mod_offsets[channel];
    uint8_t c = opl_car_offsets[channel];

    shadow_ksl_c[channel] = p->c_ksl & 0xC0;
    OPL_SetVolume(channel, volume); // Once: the patch's own level first would click
    if (loaded[channel] == p) return;
    loaded[channel] = p;

    OPL_Write(0x20 + m, p->m_ave);
    OPL_Write(0x20 + c, p->c_ave);
    OPL_Write(0x40 + m, p->m_ksl);
    OPL_Write(0x60 + m, p->m_atdec);
    OPL_Write(0x60 + c, p->c_atdec);
    OPL_Write(0x80 + m, p->m_susrel);
    OPL_Write(0x80 + c, p->c_susrel);
    OPL_Write(0xE0 + m, p->m_wave);
    OPL_Write(0xE0 + c, p->c_wave);
    OPL_Write(0xC0 + channel, p->feedback);
}

void OPL_Mute(void) {
    OPL_ForgetPatches();
    for (uint8_t i = 0; i < 9; i++) {
        write_force(0xB0 + i, 0);
        write_force(0x40 + opl_car_offsets[i], 0x3F);
        write_force(0x40 + opl_mod_offsets[i], 0x3F); // Heard too, in additive patches
    }
}
