#include <rp6502.h>
#include <string.h>
#include "input.h"

#define REPEAT_DELAY 20 // Frames before a held key repeats
#define REPEAT_RATE  4  // Frames between repeats

uint8_t keystates[KEYBOARD_BYTES];
uint8_t prev_keystates[KEYBOARD_BYTES];

static uint8_t held_key;   // The last one pressed
static uint8_t held_time;

bool key_pressed(uint8_t k) {
    if (!key(k) || key_was(k)) return false;
    held_key = k;
    held_time = 0;
    return true;
}

bool key_repeat(uint8_t k) {
    return key_pressed(k) || (k == held_key && held_time == REPEAT_DELAY && key(k));
}

static char ascii(uint8_t code) {
    if (code >= KEY_A && code <= KEY_Z) return 'A' + (code - KEY_A);
    if (code >= KEY_1 && code <= KEY_9) return '1' + (code - KEY_1);
    if (code == KEY_0) return '0';
    if (code == KEY_DOT) return '.';
    if (code == KEY_MINUS) return is_shift_down() ? '_' : '-';
    return 0;
}

char typed_character(void) {
    if (is_ctrl_down()) return 0;
    for (uint8_t k = KEY_A; k <= KEY_DOT; k++) {
        char c = ascii(k);
        if (c && key_pressed(k)) return c;
    }
    return 0;
}

void handle_input(void) {
    memcpy(prev_keystates, keystates, sizeof(keystates));
    xram0_read(keystates, KEYBOARD_INPUT, sizeof(keystates));

    if (!key(held_key)) held_time = 0;
    else if (++held_time > REPEAT_DELAY) held_time = REPEAT_DELAY - REPEAT_RATE + 1;
}
