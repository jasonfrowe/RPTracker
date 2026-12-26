#ifndef PLAYER_H
#define PLAYER_H

#include <stdbool.h>
#include <stdint.h>
#include "instruments.h"

// Bytes: 32 rows * 9 channels * 5
#define PATTERN_SIZE 1440U

extern uint8_t current_octave;
extern uint8_t current_instrument;
extern uint8_t current_volume;
extern bool effect_view_mode;
extern bool effect_typing;        // Digits go into the effect at the cursor,
extern uint8_t effect_digit;      // to this one of the four
extern bool is_follow_mode;
extern bool midi_polyphonic;

#define active_patch (user_bank[current_instrument])

void player_init(void);
void player_keys(void);           // Every frame
bool player_escape(void);
void player_panic(void);
void player_release_all(void);    // Forget what's held by hand
bool player_is_live(uint8_t ch);  // A note is held there by hand, and the song leaves it alone

void select_instrument(uint8_t inst_idx);
uint16_t get_pattern_xram_addr(uint8_t pat, uint8_t row, uint8_t chan);

#endif // PLAYER_H
