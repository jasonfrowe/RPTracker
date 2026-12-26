#include <rp6502.h>
#include "block.h"
#include "constants.h"
#include "player.h"
#include "sequencer.h"

bool selecting = false;
static uint8_t from_row, from_ch;

static PatternCell line[9]; // A row of what's copied
static uint8_t clip_rows = 0, clip_chans;

Block block_selected(void) {
    Block b = {cur_row, cur_row, cur_channel, cur_channel};
    if (selecting) {
        if (from_row < b.row0) b.row0 = from_row; else b.row1 = from_row;
        if (from_ch < b.ch0) b.ch0 = from_ch; else b.ch1 = from_ch;
    }
    return b;
}

static void start(void) {
    if (selecting) return;
    selecting = true;
    from_row = cur_row;
    from_ch = cur_channel;
}

void block_extend(int8_t rows, int8_t chans) {
    start();
    uint8_t row = cur_row + rows, ch = cur_channel + chans;
    if (row < 32) cur_row = row;
    if (ch < 9) cur_channel = ch;
}

void block_column(void) {
    Block b = block_selected();
    bool all = selecting && b.row0 == 0 && b.row1 == 31;
    start();
    from_row = 0;
    cur_row = 31;
    if (all) {
        from_ch = 0;
        cur_channel = 8;
    } else {
        from_ch = b.ch0;
        cur_channel = b.ch1;
    }
}

void block_clear(void) {
    selecting = false;
}

void block_copy(void) {
    Block b = block_selected();
    if (!selecting) b = (Block){0, 31, 0, 8};
    clip_rows = b.row1 - b.row0 + 1;
    clip_chans = b.ch1 - b.ch0 + 1;
    uint8_t size = clip_chans * sizeof(PatternCell);
    uint16_t to = CLIP_XRAM;
    _Static_assert(CLIP_XRAM + PATTERN_SIZE <= OPL_ADDR, "the clipboard");
    for (uint8_t row = b.row0; row <= b.row1; row++) {
        seq_poll();
        xram0_read(line, get_pattern_xram_addr(cur_pattern, row, b.ch0), size);
        xram0_write(to, line, size);
        to += size;
    }
    draw_status_message(selecting ? "COPIED" : "COPIED PATTERN");
}

void block_paste(bool mix) {
    if (!clip_rows) return;
    // Whole rows or columns go where they were
    Block b = block_selected();
    uint8_t row0 = clip_rows == 32 ? 0 : b.row0;
    uint8_t ch0 = clip_chans == 9 ? 0 : b.ch0;
    block_clear();

    undo_begin(EDIT_ONCE, 0);
    edit_busy = true;
    uint8_t size = clip_chans * sizeof(PatternCell);
    uint16_t from = CLIP_XRAM;
    for (uint8_t r = 0; r < clip_rows; r++) {
        xram0_read(line, from, size);
        from += size;
        for (uint8_t c = 0; c < clip_chans; c++) {
            uint8_t row = row0 + r, ch = ch0 + c;
            if (row > 31 || ch > 8) continue;
            if (mix) {
                PatternCell there;
                read_cell(cur_pattern, row, ch, &there);
                if (there.note || there.effect) continue;
            }
            edit_cell(cur_pattern, row, ch, &line[c]);
        }
        seq_poll();
    }
    edit_busy = false;

    // On to after it, to paste it again
    if (clip_rows < 32) cur_row = (row0 + clip_rows) & 31;
    draw_status_message("PASTED");
}

void block_each(Block b, EditKind kind, void (*fn)(PatternCell* cell)) {
    undo_begin(kind, get_pattern_xram_addr(cur_pattern, b.row0, b.ch0));
    edit_busy = true;
    for (uint8_t row = b.row0; row <= b.row1; row++) {
        for (uint8_t ch = b.ch0; ch <= b.ch1; ch++) {
            PatternCell cell;
            read_cell(cur_pattern, row, ch, &cell);
            fn(&cell);
            edit_cell(cur_pattern, row, ch, &cell);
            seq_poll();
        }
    }
    edit_busy = false;
}

static void erase(PatternCell* cell) {
    *cell = (PatternCell){0, 0, 0, 0};
}

void block_erase(Block b) {
    block_each(b, EDIT_ONCE, erase);
}

void block_shift_rows(bool insert, bool all) {
    Block b = block_selected();
    if (all) {
        b.ch0 = 0;
        b.ch1 = 8;
    }
    undo_begin(EDIT_ONCE, 0);
    edit_busy = true;
    // The last row to be written gets nothing
    uint8_t row = insert ? 31 : b.row0, end = insert ? b.row0 : 31;
    while (true) {
        uint8_t from = insert ? row - 1 : row + 1;
        for (uint8_t ch = b.ch0; ch <= b.ch1; ch++) {
            PatternCell cell = {0, 0, 0, 0};
            if (row != end) read_cell(cur_pattern, from, ch, &cell);
            edit_cell(cur_pattern, row, ch, &cell);
        }
        seq_poll();
        if (row == end) break;
        row = from;
    }
    edit_busy = false;
}
