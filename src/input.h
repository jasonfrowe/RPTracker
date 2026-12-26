#ifndef INPUT_H
#define INPUT_H

#include <stdbool.h>
#include <stdint.h>
#include "constants.h"
#include "usb_hid_keys.h"

extern uint8_t keystates[KEYBOARD_BYTES];
extern uint8_t prev_keystates[KEYBOARD_BYTES];

#define key(k)         (keystates[(k) >> 3] & (1 << ((k) & 7)))
#define key_was(k)     (prev_keystates[(k) >> 3] & (1 << ((k) & 7)))

#define is_shift_down() (key(KEY_LEFTSHIFT) || key(KEY_RIGHTSHIFT))
#define is_ctrl_down()  (key(KEY_LEFTCTRL)  || key(KEY_RIGHTCTRL))
#define is_alt_down()   (key(KEY_LEFTALT)   || key(KEY_RIGHTALT))

bool key_pressed(uint8_t k); // Just now
bool key_repeat(uint8_t k);  // Just now, or again as it's held

char typed_character(void);  // Of a file's name, or 0

// Once per frame
void handle_input(void);

#endif // INPUT_H
