#ifndef SEQUENCER_H
#define SEQUENCER_H

#include <stdbool.h>
#include <stdint.h>

// One clock for rows and effects, in whole numbers, so that nothing drifts:
// each frame adds the BPM. At 150 BPM a frame is a tick, and a row is 6 ticks.
#define TICK_UNITS 150
#define ROW_UNITS  (6 * TICK_UNITS)

typedef struct {
    bool is_playing;
    bool pending;      // The first row is struck by the next tick
    uint8_t bpm;       // 60-240
    uint16_t clock;    // Since the row should have begun
    uint8_t row;       // What sounds now
    uint8_t order;
    uint8_t pattern;
} SequencerState;

extern SequencerState seq;
extern uint8_t seq_pass;      // Counts the patterns that have begun, to tell takes apart

void set_bpm(uint8_t bpm);

void seq_start(uint8_t row);  // From the order slot or the pattern on screen
void seq_pause(void);
void seq_stop(void);          // And back to the beginning

// Plays the frames that have passed. Call it often: whatever takes long must
// call it on the way. It uses both XRAM portals, so set those up again after.
void seq_poll(void);
void seq_resync(void);        // Forget the frames that have passed

// One frame. False when the song would start again, if once
bool seq_tick(bool once);

#endif // SEQUENCER_H
