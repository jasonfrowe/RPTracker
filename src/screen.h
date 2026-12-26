#ifndef SCREEN_H
#define SCREEN_H

#include <stdbool.h>
#include <stdint.h>

#define GRID_SCREEN_OFFSET 28 // The grid starts at Screen Row 28

// As in XRAM
typedef struct {
    uint8_t note;       // MIDI Note (0=None, 255=Off)
    uint8_t inst;       // Instrument index
    uint8_t vol;        // Volume (0-63)
    uint16_t effect;    // 16-bit Command + Params
} PatternCell;

extern uint8_t ch_peaks[9];

extern bool edit_mode;
extern bool record_overwrite;
// What's on the screen. What plays is in seq
extern uint8_t cur_row;
extern uint8_t cur_pattern;
extern uint8_t cur_channel;

void write_cell(uint8_t pat, uint8_t row, uint8_t chan, const PatternCell* cell);
void read_cell(uint8_t pat, uint8_t row, uint8_t chan, PatternCell* cell);

void init_graphics(void);
void screen_draw(void);     // The next piece of what has changed
void update_meters(void);   // Every frame

// These only say what has changed. The cursor, the pattern and the playhead need no telling
void render_row(uint8_t row);
void render_grid(void);
void update_dashboard(void);
void update_dialog(void);
void refresh_all_ui(void);
void draw_status_message(const char* msg); // 14 characters

#endif // SCREEN_H
