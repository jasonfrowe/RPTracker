#ifndef UNDO_H
#define UNDO_H

#include <stdbool.h>
#include <stdint.h>
#include "screen.h"

// Everything that changes a song goes through here, except loading one: undo_begin(), then the edits.
// The same kind at the same place carries on with the last step, so a held key or a chord is one.
typedef enum {
    EDIT_ONCE,       // Always a step of its own
    EDIT_VOLUME, EDIT_INSTRUMENT, EDIT_EFFECT, EDIT_NOTE, EDIT_ORDER, EDIT_LENGTH,
    EDIT_BPM, EDIT_PATCH, EDIT_KNOB,
    EDIT_CHORD,      // A row, while it's stopped
    EDIT_TAKE        // What's recorded in one pass of a pattern
} EditKind;

void undo_begin(EditKind kind, uint16_t place);
void edit_cell(uint8_t pat, uint8_t row, uint8_t chan, const PatternCell* cell);
void edit_order(uint8_t slot, uint8_t pattern);
void edit_length(uint8_t length);
void edit_bpm(uint8_t bpm);
void edit_patch(uint8_t inst, uint8_t byte, uint8_t val);

bool undo(void);
bool redo(void);
void undo_forget(void);      // Another song

// Whether the song is as it was saved, also when it's come back to that by undoing
uint16_t undo_mark(void);    // Before saving, as it can be recorded into meanwhile
void undo_saved(uint16_t mark);
bool undo_is_saved(void);

// Set around many edits that let the music play between them: the sequencer erases nothing meanwhile
extern bool edit_busy;

#endif // UNDO_H
