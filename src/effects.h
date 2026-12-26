#ifndef EFFECTS_H
#define EFFECTS_H

#include <stdbool.h>
#include <stdint.h>
#include "screen.h"

// What each channel is playing, and the effects at work on it (the README has the commands)
typedef struct {
    uint8_t note;         // What the effects start from
    uint8_t sound;        // What's sounding: an arpeggio's step, or an echo
    uint8_t inst;
    uint16_t vol;         // 8.8
    int8_t detune;        // 1/32 semitones
    uint8_t strikes;      // Counts them, for the tests

    uint16_t last_effect;
    uint8_t on;           // FX_ bits

    // Arpeggio or generator
    uint8_t step_style, step_depth, step_index;
    uint16_t step_timer, step_period;

    uint8_t porta_target;
    uint16_t porta_timer, porta_period;

    uint8_t slide_speed;
    uint16_t slide_target; // 8.8

    uint8_t vib_rate, vib_depth, vib_wave;
    uint16_t vib_phase;

    uint8_t trem_rate, trem_depth, trem_wave;
    uint16_t trem_phase;

    uint16_t cut_timer, cut_period;

    uint8_t echo_vol, echo_shift;
    uint16_t echo_timer, echo_period;

    uint16_t retrig_timer, retrig_period;
} Voice;

extern Voice voices[9];

void fx_tempo(void);                              // After the BPM changes
void fx_reset(uint8_t ch);
void fx_row(uint8_t ch, const PatternCell* cell); // A new row, before its fx_tick()
void fx_tick(uint8_t ch);                         // Every frame

// By hand, on a keyboard: it takes the channel over from what was there
void fx_live(uint8_t ch, uint8_t note, uint8_t inst, uint8_t vol, int8_t detune, uint8_t vibrato);
void fx_live_vibrato(uint8_t ch, uint8_t depth);
void fx_live_bend(uint8_t ch, int8_t detune);

#endif // EFFECTS_H
