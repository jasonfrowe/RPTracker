#include <rp6502.h>
#include <string.h>
#include "sequencer.h"
#include "effects.h"
#include "opl.h"
#include "export.h"
#include "player.h"
#include "screen.h"
#include "song.h"
#include "undo.h"

SequencerState seq = {.bpm = 150};
uint8_t seq_pass;

static uint8_t seen; // The last frame that was played

void set_bpm(uint8_t bpm) {
    if (bpm < 60) bpm = 60;
    if (bpm > 240) bpm = 240;
    if (bpm != seq.bpm) settings_changed = true;
    seq.bpm = bpm;
    fx_tempo();
}

void seq_start(uint8_t row) {
    seq.row = row;
    seq.order = cur_order_idx;
    if (is_song_mode) cur_pattern = read_order_xram(cur_order_idx);
    seq.pattern = cur_pattern;
    seq.pending = true;
    seq_pass++;
    seq.is_playing = true;
}

void seq_pause(void) {
    seq.is_playing = false;
    for (uint8_t ch = 0; ch < 9; ch++) OPL_NoteOff(ch);
}

void seq_stop(void) {
    seq_pause();
    player_release_all();
    for (uint8_t ch = 0; ch < 9; ch++) fx_reset(ch);
    seq.row = 0;
    seq.order = 0;
    cur_row = 0;
    cur_order_idx = 0;
}

static void strike_row(void) {
    static PatternCell cells[9];
    _Static_assert(sizeof(cells) == 45, "a row in XRAM");

    if (edit_mode && record_overwrite && !edit_busy && !is_exporting && seq.pattern == cur_pattern) {
        static const PatternCell empty;
        undo_begin(EDIT_TAKE, seq_pass);
        for (uint8_t ch = 0; ch < 9; ch++)
            if (midi_polyphonic || ch == cur_channel) edit_cell(seq.pattern, seq.row, ch, &empty);
    }

    // All of it at once: what plays uses the portals
    xram0_read(cells, get_pattern_xram_addr(seq.pattern, seq.row, 0), sizeof(cells));
    OPL_HoldKeys();
    for (uint8_t ch = 0; ch < 9; ch++)
        if (!player_is_live(ch)) fx_row(ch, &cells[ch]);
    OPL_ReleaseKeys();
}

// The next row. False if that's where the song began
static bool advance(void) {
    if (!is_song_mode) seq.pattern = cur_pattern;
    if (++seq.row < 32) return true;
    seq.row = 0;
    seq_pass++;
    if (!is_song_mode) return true;
    bool more = ++seq.order < song_length;
    if (!more) seq.order = 0;
    seq.pattern = read_order_xram(seq.order);
    return more;
}

bool seq_tick(bool once) {
    if (!seq.is_playing) {
        // Vibrato from the mod wheel
        for (uint8_t ch = 0; ch < 9; ch++)
            if (player_is_live(ch)) fx_tick(ch);
        return true;
    }

    if (seq.pending) {
        seq.pending = false;
        seq.clock = 0;
        strike_row();
    } else {
        seq.clock += seq.bpm;
        if (seq.clock >= ROW_UNITS) {
            seq.clock -= ROW_UNITS;
            if (!advance() && once) return false;
            strike_row();
        }
    }
    for (uint8_t ch = 0; ch < 9; ch++) fx_tick(ch);
    return true;
}

void seq_poll(void) {
    uint8_t now = RIA.vsync;
    uint8_t late = now - seen;
    // After a long wait for a disk or the like, go on from here and not in a rush
    if (late > 30) seen = now - 1;
    while (seen != now) {
        seen++;
        seq_tick(false);
    }
}

void seq_resync(void) {
    seen = RIA.vsync;
}
