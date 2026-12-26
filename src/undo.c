#include <rp6502.h>
#include "undo.h"
#include "block.h"
#include "constants.h"
#include "sequencer.h"
#include "song.h"

// Each entry is a cell and what it held. Undoing swaps the two, and then it's what redoing needs
typedef struct {
    uint16_t at;     // Cells, from the first pattern's; then the order list's slots; then the length
    PatternCell cell;
} Entry;

#define PATTERN_CELLS 288U
#define AT_ORDER  (MAX_PATTERNS * PATTERN_CELLS)
#define AT_LENGTH (AT_ORDER + MAX_ORDERS)
#define STEP      0x8000 // The first of a step

#define SIZE 1024U // A power of 2. More than three whole patterns
static Entry log[SIZE];
static uint16_t first, now, last; // They only go up: undo has first to now, redo now to last

bool edit_busy = false;

static uint16_t saved;       // Where the log was then
static bool can_be_saved = true; // And whether undo or redo can get there

static EditKind last_kind;
static uint16_t last_place;
static bool new_step, carries_on;
static uint16_t step_at; // Where the last step begins

static Entry* entry(uint16_t i) {
    return &log[i & (SIZE - 1)];
}

void undo_forget(void) {
    first = now = last = 0;
    last_kind = EDIT_ONCE;
    undo_saved(0);
}

uint16_t undo_mark(void) {
    last_kind = EDIT_ONCE; // What follows is a step of its own
    return now;
}

void undo_saved(uint16_t mark) {
    saved = mark;
    can_be_saved = true;
}

bool undo_is_saved(void) {
    return can_be_saved && saved == now;
}

void undo_begin(EditKind kind, uint16_t place) {
    // Not if the last one changed nothing: what's logged is then some other step
    carries_on = !new_step && kind != EDIT_ONCE && kind == last_kind && place == last_place && now == last && now != first;
    new_step = !carries_on;
    last_kind = kind;
    last_place = place;
}

static void record(uint16_t at, const PatternCell* old) {
    if (carries_on && last_kind != EDIT_TAKE) {
        // What the step began with is there already. Mostly it's the one after the last that was
        static uint16_t found;
        found++;
        if ((uint16_t)(found - first) < (uint16_t)(now - first) && (uint16_t)(found - step_at) < (uint16_t)(now - step_at) && (entry(found)->at & ~STEP) == at) return;
        for (uint16_t i = now; i != first;) {
            Entry* e = entry(--i);
            if ((e->at & ~STEP) == at) {
                found = i;
                return;
            }
            if (e->at & STEP) break;
        }
    }
    if ((uint16_t)(now - first) == SIZE) {
        // The oldest step goes
        do first++; while (first != now && !(entry(first)->at & STEP));
    }
    // It was among what could be redone, or it's too long ago
    if ((uint16_t)(saved - first) > (uint16_t)(now - first)) can_be_saved = false;
    Entry* e = entry(now++);
    last = now;
    e->at = at;
    if (new_step || (uint16_t)(now - first) == 1) {
        e->at |= STEP;
        step_at = now - 1;
    }
    e->cell = *old;
    new_step = false;
}

void edit_cell(uint8_t pat, uint8_t row, uint8_t chan, const PatternCell* cell) {
    PatternCell old;
    read_cell(pat, row, chan, &old);
    if (old.note == cell->note && old.inst == cell->inst && old.vol == cell->vol && old.effect == cell->effect) return;
    record(pat * PATTERN_CELLS + row * 9 + chan, &old);
    write_cell(pat, row, chan, cell);
    if (pat == cur_pattern) render_row(row);
}

void edit_order(uint8_t slot, uint8_t pattern) {
    PatternCell old = {read_order_xram(slot), 0, 0, 0};
    record(AT_ORDER + slot, &old);
    write_order_xram(slot, pattern);
}

static void set_length(uint8_t length) {
    song_length = length;
    if (cur_order_idx >= length) cur_order_idx = length - 1;
    if (seq.order >= length) seq.order = length - 1;
}

void edit_length(uint8_t length) {
    PatternCell old = {(uint8_t)song_length, 0, 0, 0};
    record(AT_LENGTH, &old);
    set_length(length);
}

static void swap(Entry* e) {
    uint16_t at = e->at & ~STEP;
    PatternCell was = {0, 0, 0, 0};
    if (at >= AT_ORDER) {
        if (at == AT_LENGTH) {
            was.note = (uint8_t)song_length;
            set_length(e->cell.note);
        } else {
            cur_order_idx = (uint8_t)(at - AT_ORDER);
            was.note = read_order_xram(cur_order_idx);
            write_order_xram(cur_order_idx, e->cell.note);
        }
        cur_pattern = read_order_xram(cur_order_idx);
    } else {
        uint16_t addr = at * sizeof(PatternCell);
        xram0_read(&was, addr, sizeof(was));
        xram0_write(addr, &e->cell, sizeof(was));
        // To where it was
        cur_pattern = at / PATTERN_CELLS;
        at %= PATTERN_CELLS;
        cur_row = at / 9;
        cur_channel = at % 9;
        render_row(cur_row);
    }
    e->cell = was;
    seq_poll();
}

static void done(void) {
    edit_busy = false;
    last_kind = EDIT_ONCE;
    update_dashboard();
}

bool undo(void) {
    if (now == first) return false;
    block_clear();
    edit_busy = true;
    Entry* e;
    do {
        e = entry(--now);
        swap(e);
    } while (!(e->at & STEP) && now != first);
    done();
    return true;
}

bool redo(void) {
    if (now == last) return false;
    block_clear();
    edit_busy = true;
    do swap(entry(now++)); while (now != last && !(entry(now)->at & STEP));
    done();
    return true;
}
