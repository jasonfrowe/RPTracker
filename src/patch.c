#include <rp6502.h>
#include <string.h>
#include "patch.h"
#include "effects.h"
#include "opl.h"
#include "player.h"
#include "screen.h"
#include "undo.h"

bool patch_editing = false;
uint8_t patch_x = 0, patch_y = 0;

// A part of a byte: of the modulator, and the carrier's is 5 further on
typedef struct {
    char label[8];
    uint8_t byte, shift, mask;
} Field;

enum { WAVE = 5, LEVEL = 6, KEY_LEVEL = 7, TREMOLO = 8, FEEDBACK = 12, TYPE = 13 };

static const Field fields[14] = {
    {"ATTACK",  2, 4, 15}, {"DECAY",   2, 0, 15},
    {"SUSTAIN", 3, 4, 15}, {"RELEASE", 3, 0, 15},
    {"MULT",    0, 0, 15}, {"WAVE",    4, 0, 3},
    {"LEVEL",   1, 0, 63}, {"KEYLEV",  1, 6, 3},
    {"TREMOLO", 0, 7, 1},  {"VIBRATO", 0, 6, 1},
    {"HOLD",    0, 5, 1},  {"KEYRATE", 0, 4, 1},
    {"FEEDBK", 10, 1, 7},  {"TYPE",   10, 0, 1},
};

static OPL_Patch copied;
static bool has_copy = false;

static uint8_t index_of(uint8_t x, uint8_t y) {
    return y * 2 + (x & 1);
}

static uint8_t byte_of(uint8_t x, uint8_t y) {
    return fields[index_of(x, y)].byte + (x > 1 ? 5 : 0);
}

// The carrier's level is the note's volume
static bool is_by_note(uint8_t x, uint8_t y) {
    return x > 1 && index_of(x, y) == LEVEL;
}

// Between what the chip has and what's shown, either way: more is louder, and steeper
static uint8_t turn(uint8_t field, uint8_t val) {
    if (field == LEVEL) return 63 - val;
    if (field == KEY_LEVEL && (val == 1 || val == 2)) return 3 - val;
    return val;
}

static uint8_t get(uint8_t x, uint8_t y) {
    uint8_t i = index_of(x, y);
    const Field* f = &fields[i];
    return turn(i, ((const uint8_t*)&active_patch)[byte_of(x, y)] >> f->shift & f->mask);
}

const char* patch_label(uint8_t x, uint8_t y) {
    return fields[index_of(x, y)].label;
}

const char* patch_value(uint8_t x, uint8_t y) {
    static const char waves[4][5] = {"SINE", "HALF", "ABS ", "QRTR"};
    static const char slopes[4][5] = {"OFF ", "1.5 ", "3.0 ", "6.0 "}; // dB an octave
    static const char hex[] = "0123456789ABCDEF";
    static char text[] = "    ";
    uint8_t i = index_of(x, y), val = get(x, y);

    if (is_by_note(x, y)) return "NOTE";
    if (i == WAVE) return waves[val];
    if (i == KEY_LEVEL) return slopes[val];
    if (i == TYPE) return val ? "ADD " : "FM  ";
    if (i >= TREMOLO && i < FEEDBACK) return val ? "ON  " : "OFF ";
    text[0] = i == LEVEL ? hex[val >> 4] : ' ';
    text[1] = hex[val & 15];
    return text;
}

void patch_move(int8_t dx, int8_t dy) {
    uint8_t x = patch_x + dx, y = patch_y + dy;
    if (y < PATCH_ROWS) patch_y = y;
    if (x < (patch_y == PATCH_ROWS - 1 ? 2 : 4)) patch_x = x;
    if (patch_y == PATCH_ROWS - 1) patch_x &= 1;
    update_dashboard();
}

void patch_nudge(int8_t delta) {
    if (is_by_note(patch_x, patch_y)) return;
    uint8_t i = index_of(patch_x, patch_y), byte = byte_of(patch_x, patch_y);
    const Field* f = &fields[i];
    int8_t val = (int8_t)get(patch_x, patch_y) + delta;
    if (val < 0) val = 0;
    if (val > f->mask) val = f->mask;

    uint8_t old = ((const uint8_t*)&active_patch)[byte];
    undo_begin(EDIT_PATCH, (uint16_t)current_instrument << 8 | patch_x << 4 | patch_y);
    edit_patch(current_instrument, byte, (old & ~(f->mask << f->shift)) | turn(i, (uint8_t)val) << f->shift);
}

static void replace(const OPL_Patch* from) {
    undo_begin(EDIT_ONCE, 0);
    for (uint8_t i = 0; i < sizeof(OPL_Patch); i++) edit_patch(current_instrument, i, ((const uint8_t*)from)[i]);
}

void patch_copy(void) {
    copied = active_patch;
    has_copy = true;
    draw_status_message("COPIED INST");
}

void patch_paste(void) {
    if (!has_copy) return;
    replace(&copied);
    draw_status_message("PASTED INST");
}

void patch_reset(void) {
    replace(&gm_bank[current_instrument]);
    draw_status_message("RESET INST");
}

void patch_set(uint8_t inst, uint8_t byte, uint8_t val) {
    static const uint8_t regs[5] = {0x20, 0x40, 0x60, 0x80, 0xE0};
    ((uint8_t*)&user_bank[inst])[byte] = val;
    OPL_ForgetPatches();
    for (uint8_t ch = 0; ch < 9; ch++) {
        if (voices[ch].inst != inst) continue;
        if (byte == 10) OPL_Write(0xC0 + ch, val);
        else if (byte == 6) OPL_SetKeyLevel(ch, val);
        else if (byte < 5) OPL_Write(regs[byte] + opl_mod_offsets[ch], val);
        else OPL_Write(regs[byte - 5] + opl_car_offsets[ch], val);
    }
    update_dashboard();
}
