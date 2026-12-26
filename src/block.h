#ifndef BLOCK_H
#define BLOCK_H

#include <stdbool.h>
#include <stdint.h>
#include "screen.h"
#include "undo.h"

typedef struct {
    uint8_t row0, row1, ch0, ch1; // All of them in it
} Block;

// The selection reaches from where Shift was first held to the cursor. While there is one, the
// screen doesn't follow the music
extern bool selecting;

Block block_selected(void);              // Or only the cursor's cell
void block_extend(int8_t rows, int8_t chans);
void block_column(void);                 // The channel; and then the pattern
void block_clear(void);

void block_copy(void);                   // With nothing selected, the pattern
void block_paste(bool mix);              // mix: only onto empty cells
void block_erase(Block b);
// Makes a row at the cursor or takes one away, in the selected channels or all: what's below it moves
void block_shift_rows(bool insert, bool all);
// Each cell that fn changes
void block_each(Block b, EditKind kind, void (*fn)(PatternCell* cell));

#endif // BLOCK_H
