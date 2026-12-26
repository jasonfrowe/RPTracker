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

void handle_input(void) {
    memcpy(prev_keystates, keystates, sizeof(keystates));
    xram0_read(keystates, KEYBOARD_INPUT, sizeof(keystates));

    if (!key(held_key)) held_time = 0;
    else if (++held_time > REPEAT_DELAY) held_time = REPEAT_DELAY - REPEAT_RATE + 1;
}
