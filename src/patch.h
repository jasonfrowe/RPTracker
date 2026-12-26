#ifndef PATCH_H
#define PATCH_H

#include <stdbool.h>
#include <stdint.h>
#include "instruments.h"

// The instrument editor, in the operators' panels: four columns, two for each operator. The last
// row has only two, which are for both
#define PATCH_ROWS 7

extern bool patch_editing;
extern uint8_t patch_x, patch_y;

const char* patch_label(uint8_t x, uint8_t y);
const char* patch_value(uint8_t x, uint8_t y);  // 4 characters

void patch_move(int8_t dx, int8_t dy);
void patch_nudge(int8_t delta);
void patch_copy(void);
void patch_paste(void);
void patch_reset(void);         // To what the bank has

// A byte of an instrument, there and in the channels that are playing it. For undo.c: edits go through edit_patch()
void patch_set(uint8_t inst, uint8_t byte, uint8_t val);

#endif // PATCH_H
