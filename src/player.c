#include <rp6502.h>
#include <stddef.h>
#include <string.h>
#include "player.h"
#include "block.h"
#include "effects.h"
#include "export.h"
#include "input.h"
#include "midi.h"
#include "opl.h"
#include "patch.h"
#include "screen.h"
#include "sequencer.h"
#include "song.h"
#include "undo.h"

// UI Toggle: false = Volume/Instrument, true = 16-bit Effect
bool effect_view_mode = false;
bool is_follow_mode = true;

bool effect_typing = false;
uint8_t effect_digit = 0;

uint8_t current_instrument = 0;
uint8_t current_octave = 3;
uint8_t current_volume = 63;
bool midi_polyphonic = false;

// Notes held by hand. 0 is none
static uint8_t key_note = 0;     // On the computer's keyboard,
static uint8_t key_code;         // with this key,
static uint8_t key_channel;      // on this channel
static uint8_t midi_notes[9];
static uint8_t midi_note_rows[9]; // Where each was recorded

static int8_t bend = 0;          // 1/32 semitones
static uint8_t mod_wheel = 0;

uint16_t get_pattern_xram_addr(uint8_t pat, uint8_t row, uint8_t chan) {
    return pat * PATTERN_SIZE + row * 45U + chan * 5U;
}

void select_instrument(uint8_t inst_idx) {
    current_instrument = inst_idx;
    update_dashboard();
}

void player_init(void) {
    memcpy(user_bank, gm_bank, sizeof(user_bank));
    set_bpm(150);
}

bool player_is_live(uint8_t ch) {
    return midi_notes[ch] || (key_note && ch == key_channel);
}

void player_release_all(void) {
    key_note = 0;
    memset(midi_notes, 0, sizeof(midi_notes));
}

void player_panic(void) {
    seq_pause();
    player_release_all();
    for (uint8_t ch = 0; ch < 9; ch++) {
        fx_reset(ch);
        ch_peaks[ch] = 0;
    }
    OPL_Mute();
}

static void cursor_down(void) {
    cur_row = (cur_row + 1) & 31;
}

// ============================================================================
// PLAYING BY HAND, ON THE COMPUTER'S KEYBOARD
// ============================================================================

// Piano Mapping: from C of the current octave
static const uint8_t piano[26][2] = {
    // Lower Row
    {KEY_Z, 0}, {KEY_S, 1}, {KEY_X, 2}, {KEY_D, 3}, {KEY_C, 4}, {KEY_V, 5}, {KEY_G, 6},
    {KEY_B, 7}, {KEY_H, 8}, {KEY_N, 9}, {KEY_J, 10}, {KEY_M, 11}, {KEY_COMMA, 12},
    // Upper Row
    {KEY_Q, 12}, {KEY_2, 13}, {KEY_W, 14}, {KEY_3, 15}, {KEY_E, 16}, {KEY_R, 17},
    {KEY_5, 18}, {KEY_T, 19}, {KEY_6, 20}, {KEY_Y, 21}, {KEY_7, 22}, {KEY_U, 23}, {KEY_I, 24},
};

static void release_key(void) {
    // While a song plays, the note goes on as it will when it's played back
    if (key_note && !seq.is_playing) OPL_NoteOff(key_channel);
    key_note = 0;
}

static void piano_keys(void) {
    const uint8_t* hit = NULL;
    for (uint8_t i = 0; i < 26; i++)
        if (key_pressed(piano[i][0])) hit = piano[i];

    if (!hit) {
        if (key_note && !key(key_code)) release_key();
        return;
    }

    release_key();
    key_code = hit[0];
    key_note = (current_octave + 1) * 12 + hit[1];
    key_channel = cur_channel;
    fx_live(key_channel, key_note, current_instrument, current_volume, 0, 0);

    if (edit_mode && !patch_editing) {
        PatternCell c;
        read_cell(cur_pattern, cur_row, cur_channel, &c);
        c.note = key_note;
        c.inst = current_instrument;
        c.vol = current_volume;
        undo_begin(seq.is_playing ? EDIT_TAKE : EDIT_ONCE, seq_pass);
        edit_cell(cur_pattern, cur_row, cur_channel, &c);
        block_clear();
        // The sequencer moves it along if it's playing
        if (!seq.is_playing) cursor_down();
    }
}

// ============================================================================
// EDITING
// ============================================================================

static uint8_t nudge_nibble(uint8_t byte, bool high, int8_t delta) {
    if (high) return byte + (uint8_t)(delta * 16);
    return (byte & 0xF0) | ((byte + delta) & 0x0F);
}

// ============================================================================
// TYPING EFFECTS
// ============================================================================

static void stop_typing(void) {
    if (effect_typing) render_row(cur_row);
    effect_typing = false;
}

static void start_typing(void) {
    block_clear();
    effect_view_mode = true;
    effect_typing = true;
    effect_digit = 0;
    render_row(cur_row);
}

static void type_digit(uint8_t digit) {
    block_clear();
    PatternCell c;
    read_cell(cur_pattern, cur_row, cur_channel, &c);
    uint8_t shift = 12 - effect_digit * 4;
    c.effect = (c.effect & ~(0xFU << shift)) | (uint16_t)digit << shift;
    undo_begin(EDIT_EFFECT, get_pattern_xram_addr(cur_pattern, cur_row, cur_channel));
    edit_cell(cur_pattern, cur_row, cur_channel, &c);
    render_row(cur_row);
    effect_digit = (effect_digit + 1) & 3;
    if (!effect_digit) cursor_down();
}

static void typing_keys(void) {
    for (uint8_t i = 0; i < 16; i++) {
        uint8_t k = i == 0 ? KEY_0 : i < 10 ? KEY_1 + i - 1 : KEY_A + i - 10;
        if (key_pressed(k)) type_digit(i);
    }
    if (key_pressed(KEY_BACKSPACE) || key_pressed(KEY_DELETE)) {
        PatternCell c;
        read_cell(cur_pattern, cur_row, cur_channel, &c);
        c.effect = 0;
        undo_begin(EDIT_ONCE, 0);
        edit_cell(cur_pattern, cur_row, cur_channel, &c);
        effect_digit = 0;
        render_row(cur_row);
    }
}

// What a key does to each cell of the selection
static int8_t nudge;

static uint8_t nudge_volume(uint8_t vol) {
    int8_t v = (int8_t)vol + nudge;
    return v < 0 ? 0 : v > 63 ? 63 : v;
}

// One cell can be given anything, but a selection's empty cells stay empty
static bool skips(bool empty) {
    return selecting && empty;
}

static void nudge_cell_effect_hi(PatternCell* c) {
    if (skips(!c->effect)) return;
    c->effect = (uint16_t)nudge_nibble(c->effect >> 8, is_shift_down(), nudge) << 8 | (c->effect & 0xFF);
}

static void nudge_cell_effect_lo(PatternCell* c) {
    if (skips(!c->effect)) return;
    c->effect = (c->effect & 0xFF00) | nudge_nibble((uint8_t)c->effect, is_shift_down(), nudge);
}

static void nudge_cell_volume(PatternCell* c) {
    if (skips(!c->note || c->note == 255)) return;
    c->vol = nudge_volume(c->vol);
}

static void nudge_cell_instrument(PatternCell* c) {
    if (skips(!c->note || c->note == 255)) return;
    c->inst += nudge;
}

static void nudge_cell_note(PatternCell* c) {
    if (c->note == 0 || c->note == 255) return;
    int16_t n = (int16_t)c->note + nudge;
    c->note = n < 12 ? 12 : n > 119 ? 119 : (uint8_t)n; // C-0 to B-8
}

static void modify_effect_low(int8_t delta) {
    nudge = delta;
    block_each(block_selected(), EDIT_EFFECT, nudge_cell_effect_lo);
}

static void modify_volume_effects(int8_t delta) {
    nudge = delta;
    if (effect_view_mode) {
        block_each(block_selected(), EDIT_EFFECT, nudge_cell_effect_hi);
    } else if (is_shift_down()) {
        block_each(block_selected(), EDIT_VOLUME, nudge_cell_volume);
    } else {
        current_volume = nudge_volume(current_volume);
        update_dashboard();
    }
}

static void modify_instrument(int8_t delta) {
    stop_typing();
    effect_view_mode = false; // So that the instrument shows
    nudge = delta;
    if (is_shift_down() && !patch_editing) block_each(block_selected(), EDIT_INSTRUMENT, nudge_cell_instrument);
    else select_instrument(current_instrument + delta);
}

static void modify_note(int8_t delta) {
    if (!edit_mode) return;
    nudge = is_shift_down() ? delta * 12 : delta;

    Block b = block_selected();
    if (is_alt_down()) {
        b.row0 = 0;
        b.row1 = 31;
    }
    block_each(b, EDIT_NOTE, nudge_cell_note);

    PatternCell c;
    read_cell(cur_pattern, cur_row, cur_channel, &c);
    if (!selecting && !is_alt_down() && !seq.is_playing && c.note && c.note != 255)
        fx_live(cur_channel, c.note, c.inst, c.vol > 63 ? 63 : c.vol, 0, 0); // To hear it
}

static void change_pattern(int8_t delta) {
    block_clear();
    cur_pattern = (cur_pattern + delta) & (MAX_PATTERNS - 1);
}

static void handle_song_order_input(void) {
    int8_t delta = key_repeat(KEY_F12) - key_repeat(KEY_F11);
    if (!delta) return;
    block_clear();

    if (is_shift_down()) {
        // The pattern in this slot
        uint8_t p = read_order_xram(cur_order_idx);
        undo_begin(EDIT_ORDER, cur_order_idx);
        edit_order(cur_order_idx, (p + delta) & (MAX_PATTERNS - 1));
    } else if (is_alt_down()) {
        // The song's length
        uint16_t length = song_length + delta;
        if (length < 1 || length > MAX_ORDERS_USER) return;
        undo_begin(EDIT_LENGTH, 0);
        edit_length((uint8_t)length);
    } else if (delta > 0) {
        cur_order_idx = cur_order_idx + 1 < song_length ? cur_order_idx + 1 : 0;
    } else {
        cur_order_idx = cur_order_idx ? cur_order_idx - 1 : song_length - 1;
    }

    cur_pattern = read_order_xram(cur_order_idx);
    if (is_song_mode && is_follow_mode) {
        // The music goes where the cursor does
        seq.order = cur_order_idx;
        seq.pattern = cur_pattern;
    }
    update_dashboard();
}

static void handle_editing(void) {
    if (!edit_mode) return;

    if (!effect_typing && (key_pressed(KEY_BACKSPACE) || key_pressed(KEY_DELETE))) {
        block_erase(block_selected());
        block_clear();
    }

    if (key_pressed(KEY_GRAVE)) {
        // Note Off, and it stops the effects
        PatternCell off = {255, current_instrument, 0, 0xF000};
        undo_begin(EDIT_ONCE, 0);
        edit_cell(cur_pattern, cur_row, cur_channel, &off);
        block_clear();
        cursor_down();
    }
}

// ============================================================================
// THE OTHER KEYS
// ============================================================================

static void toggle_play(void) {
    if (seq.is_playing) seq_pause();
    else seq_start(is_follow_mode ? cur_row : seq.row);
}

static void toggle_song_mode(void) {
    is_song_mode = !is_song_mode;
    if (is_song_mode) seq.order = cur_order_idx;
    update_dashboard();
}

static void ctrl_keys(void) {
    if (key_pressed(KEY_S)) open_dialog(DIALOG_SAVE);
    if (key_pressed(KEY_O)) ask_load();
    if (key_pressed(KEY_C)) {
        if (patch_editing) patch_copy();
        else block_copy();
    }
    if (key_pressed(KEY_X) && selecting) {
        block_copy();
        block_erase(block_selected());
        block_clear();
        draw_status_message("CUT");
    }
    if (key_repeat(KEY_V)) {
        if (patch_editing) patch_paste();
        else block_paste(is_shift_down());
    }
    if (!patch_editing) {
        if (key_pressed(KEY_A)) block_column();
        if (key_repeat(KEY_I)) block_shift_rows(true, is_shift_down());
        if (key_repeat(KEY_D)) block_shift_rows(false, is_shift_down());
    }
    if (key_repeat(KEY_Z)) {
        if (is_shift_down()) draw_status_message(redo() ? "REDONE" : "NO MORE REDO");
        else draw_status_message(undo() ? "UNDONE" : "NO MORE UNDO");
    }
    if (key_repeat(KEY_Y)) draw_status_message(redo() ? "REDONE" : "NO MORE REDO");
    if (key_pressed(KEY_P)) {
        midi_polyphonic = !midi_polyphonic;
        update_dashboard();
    }
    if (key_pressed(KEY_R)) {
        record_overwrite = !record_overwrite;
        update_dashboard();
    }
    if (key_pressed(KEY_E)) {
        draw_status_message(export_song() ? "EXPORTED" : "EXPORT FAILED");
        update_dashboard();
    }
}

static void grid_keys(void) {
    int8_t rows = !!key_repeat(KEY_DOWN) - !!key_repeat(KEY_UP);
    int8_t chans = !!key_repeat(KEY_RIGHT) - !!key_repeat(KEY_LEFT);
    if (rows || chans) {
        if (is_shift_down()) {
            block_extend(rows, chans);
        } else {
            block_clear();
            cur_row = (cur_row + rows) & 31; // Round the ends
            uint8_t ch = cur_channel + chans;
            if (effect_typing && chans) {
                // Through the digits first
                uint8_t digit = effect_digit + chans;
                if (digit < 4) ch = cur_channel;
                if (ch < 9) effect_digit = digit & 3;
                render_row(cur_row);
            }
            if (ch < 9) cur_channel = ch;
        }
    }

    handle_editing();
    if (key_repeat(KEY_INSERT)) block_shift_rows(true, is_shift_down());
    if (effect_typing) typing_keys();

    if (key_repeat(KEY_LEFTBRACE)) modify_volume_effects(-1);
    if (key_repeat(KEY_RIGHTBRACE)) modify_volume_effects(1);
    if (key_repeat(KEY_SEMICOLON)) modify_effect_low(-1);
    if (key_repeat(KEY_APOSTROPHE)) modify_effect_low(1);
    if (key_repeat(KEY_MINUS)) modify_note(-1);
    if (key_repeat(KEY_EQUAL)) modify_note(1);

    if (key_pressed(KEY_SLASH)) {
        stop_typing();
        effect_view_mode = !effect_view_mode;
    }
    if (key_pressed(KEY_BACKSLASH) || key_pressed(KEY_HASHTILDE)) {
        if (effect_typing) stop_typing();
        else start_typing();
    }
}

static void patch_keys(void) {
    int8_t dx = !!key_repeat(KEY_RIGHT) - !!key_repeat(KEY_LEFT);
    int8_t dy = !!key_repeat(KEY_DOWN) - !!key_repeat(KEY_UP);
    if (dx || dy) patch_move(dx, dy);

    int8_t delta = !!key_repeat(KEY_EQUAL) - !!key_repeat(KEY_MINUS) + !!key_repeat(KEY_RIGHTBRACE) - !!key_repeat(KEY_LEFTBRACE);
    if (delta) patch_nudge(is_shift_down() ? delta * 4 : delta);
    if (key_pressed(KEY_DELETE) || key_pressed(KEY_BACKSPACE)) patch_reset();
}

// Out of whatever it's in. False if that's nothing
bool player_escape(void) {
    if (effect_typing) stop_typing();
    else if (selecting) block_clear();
    else if (patch_editing) {
        patch_editing = false;
        update_dashboard();
    }
    else return false;
    return true;
}

void player_keys(void) {
    if (is_ctrl_down()) {
        release_key();
        ctrl_keys();
        return;
    }

    if (key_pressed(KEY_ENTER)) {
        if (is_shift_down()) {
            seq_stop();
            if (is_song_mode) cur_pattern = read_order_xram(0);
        } else {
            toggle_play();
        }
    }

    if (key_pressed(KEY_TAB)) {
        stop_typing();
        block_clear();
        patch_editing = !patch_editing;
        update_dashboard();
    }
    if (key_pressed(KEY_SPACE)) edit_mode = !edit_mode;

    if (patch_editing) patch_keys();
    else grid_keys();

    if (effect_typing) release_key();
    else piano_keys();

    if (key_pressed(KEY_F1) && current_octave > 0) { current_octave--; update_dashboard(); }
    if (key_pressed(KEY_F2) && current_octave < 8) { current_octave++; update_dashboard(); }

    if (key_repeat(KEY_F3)) modify_instrument(-1);
    if (key_repeat(KEY_F4)) modify_instrument(1);

    if (key_pressed(KEY_F5)) { // Pick the instrument and volume under the cursor
        PatternCell cell;
        read_cell(cur_pattern, cur_row, cur_channel, &cell);
        if (cell.note != 0 && cell.note != 255) {
            current_volume = cell.vol > 63 ? 63 : cell.vol;
            select_instrument(cell.inst);
        }
    }

    if (key_pressed(KEY_F6)) {
        is_follow_mode = !is_follow_mode;
        if (is_follow_mode) block_clear();
        update_dashboard();
    }

    if (key_repeat(KEY_F7)) {
        edit_bpm(is_shift_down() ? seq.bpm - 1 : seq.bpm + 1);
    }

    if (key_pressed(KEY_F8)) toggle_song_mode();
    if (key_repeat(KEY_F9)) change_pattern(-1);
    if (key_repeat(KEY_F10)) change_pattern(1);
    handle_song_order_input();
}

// ============================================================================
// MIDI
// ============================================================================

// MIDI Channel 10 is a drum kit, on two ranges of pads: Roland's 32-39 and Yamaha's 44-51
static uint8_t drum_instrument(uint8_t note) {
    static const uint8_t kit[8] = {
        253, // Bass Drum
        254, // Snare
        255, // Closed Hat
        180, // Open Hat
        119, // Clap
        173, // Cowbell
        179, // Tom
        183, // Crash
    };
    if (note >= 32 && note <= 39) return kit[note - 32];
    if (note >= 44 && note <= 51) return kit[note - 44];
    return 0;
}

// Where a note played by hand goes: the row that sounds, if it's on the screen
static uint8_t record_row(void) {
    return seq.is_playing && seq.pattern == cur_pattern ? seq.row : cur_row;
}

static uint8_t free_voice(uint8_t note) {
    static uint8_t next = 0;
    // The same note again: on the same voice
    for (uint8_t ch = 0; ch < 9; ch++)
        if (midi_notes[ch] == note) return ch;
    // Round robin, so that releases can fade. If all are held, the next one is taken
    uint8_t ch = next;
    for (uint8_t i = 0; i < 9 && midi_notes[ch]; i++) ch = ch < 8 ? ch + 1 : 0;
    next = ch < 8 ? ch + 1 : 0;
    return ch;
}

void midi_process_note_on(uint8_t chan, uint8_t note, uint8_t velocity) {
    uint8_t vol = velocity >> 1;
    if (!vol) vol = 1;
    if (vol > current_volume) vol = current_volume; // The knob is a limiter

    uint8_t inst = current_instrument, play_note = note;
    uint8_t drum = chan == 9 ? drum_instrument(note) : 0;
    if (drum) {
        inst = drum;
        play_note = 48; // Always C3
    }

    uint8_t ch = midi_polyphonic ? free_voice(note) : chan < 9 ? chan : cur_channel;
    fx_live(ch, play_note, inst, vol, drum ? 0 : bend, drum ? 0 : mod_wheel >> 3);
    midi_notes[ch] = note;

    uint8_t row = record_row();
    midi_note_rows[ch] = row;
    if (edit_mode && !patch_editing) {
        PatternCell c;
        read_cell(cur_pattern, row, ch, &c);
        c.note = play_note;
        c.inst = inst;
        c.vol = vol;
        if (seq.is_playing) undo_begin(EDIT_TAKE, seq_pass);
        else undo_begin(midi_polyphonic ? EDIT_CHORD : EDIT_ONCE, get_pattern_xram_addr(cur_pattern, row, 0));
        edit_cell(cur_pattern, row, ch, &c);
        // A chord moves on when it's released
        if (!midi_polyphonic && !seq.is_playing) cursor_down();
    }
}

void midi_process_note_off(uint8_t chan, uint8_t note) {
    (void)chan;
    if (note == 0) return; // It's no note here
    // Whichever channel has it: the cursor and the mode may have changed
    uint8_t ch = 0;
    while (midi_notes[ch] != note) if (++ch == 9) return;

    OPL_NoteOff(ch);
    fx_reset(ch);
    midi_notes[ch] = 0;
    if (!edit_mode || patch_editing) return;

    if (seq.is_playing) {
        uint8_t row = record_row();
        if (row != midi_note_rows[ch]) {
            PatternCell c;
            read_cell(cur_pattern, row, ch, &c);
            if (c.note == 0) {
                PatternCell off = {255, current_instrument, 0, 0xF000};
                undo_begin(EDIT_TAKE, seq_pass);
                edit_cell(cur_pattern, row, ch, &off);
            }
        }
    } else if (midi_polyphonic) {
        for (ch = 0; ch < 9; ch++) if (midi_notes[ch]) return;
        cursor_down();
    }
}

void midi_process_pitch_bend(uint8_t chan, uint16_t pb_val) {
    (void)chan;
    bend = (int8_t)((int16_t)(pb_val - 8192) / 128); // 2 semitones either way
    for (uint8_t ch = 0; ch < 9; ch++)
        if (midi_notes[ch]) fx_live_bend(ch, bend);
}

static uint8_t midi_bank[16] = {0};

void midi_process_program_change(uint8_t chan, uint8_t program) {
    uint8_t bank = midi_bank[chan & 0x0F];
    uint16_t patch_idx = ((uint16_t)bank * 128) + (program & 0x7F);
    if (patch_idx > 255) patch_idx = 255;
    select_instrument((uint8_t)patch_idx);
}

static void knob(uint8_t byte, uint8_t val) {
    undo_begin(EDIT_KNOB, (uint16_t)current_instrument << 8 | byte);
    edit_patch(current_instrument, byte, val);
}

void midi_process_cc(uint8_t chan, uint8_t cc_num, uint8_t cc_val) {
    uint8_t byte = (uint16_t)cc_val * 255 / 127;

    switch (cc_num) {
        case 0:
        case 32: // Bank Select MSB/LSB
            midi_bank[chan & 0x0F] = (cc_val > 0) ? 1 : 0;
            break;

        case 74: // Knob 1 -> Instrument Select (scaled to full 0-255 patch range)
            select_instrument(byte);
            break;
            
        case 71: // Knob 2 -> Volume Select (0-63)
            current_volume = cc_val >> 1;
            update_dashboard();
            break;
            
        case 76: // Knob 3 -> BPM (60-240)
            edit_bpm(60 + ((uint16_t)cc_val * 180 / 127));
            break;

        case 77: // Knob 4 -> Feedback Select (0-15)
            knob(offsetof(OPL_Patch, feedback), cc_val >> 3);
            break;

        // --- OP1 (Modulator) CCs ---
        case 93: knob(offsetof(OPL_Patch, m_ave), byte); break;    // Knob 5: MULT/VIB
        case 18: knob(offsetof(OPL_Patch, m_ksl), byte); break;    // Knob 6: KSL/LEV
        case 19: knob(offsetof(OPL_Patch, m_atdec), byte); break;  // Knob 7: ATT/DEC
        case 16: knob(offsetof(OPL_Patch, m_susrel), byte); break; // Knob 8: SUS/REL

        // --- OP2 (Carrier) CCs ---
        case 82: knob(offsetof(OPL_Patch, c_ave), byte); break;    // Fader 1: MULT/VIB
        case 83: knob(offsetof(OPL_Patch, c_ksl), byte); break;    // Fader 2: KSL/LEV
        case 85: knob(offsetof(OPL_Patch, c_atdec), byte); break;  // Fader 3: ATT/DEC
        case 17: knob(offsetof(OPL_Patch, c_susrel), byte); break; // Fader 4: SUS/REL

        case 1: // Mod Wheel -> Vibrato Depth
            mod_wheel = cc_val;
            for (uint8_t ch = 0; ch < 9; ch++)
                if (midi_notes[ch]) fx_live_vibrato(ch, cc_val >> 3);
            break;
    }

    // Pads
    if (cc_val == 0) return;
    switch (cc_num) {
        case 63: toggle_play(); break;
        case 62: seq_stop(); break;
        case 60: edit_mode = !edit_mode; break;
        case 61: player_panic(); break;
        case 59: toggle_song_mode(); break;
        case 58: midi_polyphonic = !midi_polyphonic; update_dashboard(); break;
        case 56: change_pattern(-1); break;
        case 57: change_pattern(1); break;
    }
}
