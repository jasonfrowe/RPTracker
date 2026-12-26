#include <rp6502.h>
#include <string.h>
#include "screen.h"
#include "block.h"
#include "constants.h"
#include "files.h"
#include "instruments.h"
#include "player.h"
#include "sequencer.h"
#include "song.h"

// Nothing here is drawn where it changes. The rest of the program says what has, and
// screen_draw() draws it from the main loop a piece at a time. Every piece starts with
// at(), which lets the music play first: so a whole page can change without it waiting.

uint8_t ch_peaks[9]; // 0-63

uint8_t cur_pattern = 0;
uint8_t cur_row = 0;
uint8_t cur_channel = 0;
bool edit_mode = false;
bool record_overwrite = false;

enum { DIRTY_FRAME = 1, DIRTY_VALUES = 2, DIRTY_OPERATORS = 4, DIRTY_ORDER = 8, DIRTY_HEADERS = 16, DIRTY_DIALOG = 32, DIRTY_MESSAGE = 64 };
static uint8_t dirty;
static bool row_dirty[32];
static const char* message = "";
static uint8_t message_time;

#define NO_ROW 255

static uint16_t text_addr(uint8_t x, uint8_t y) {
    return TEXT_ADDR + (y * 80U + x) * 3;
}

static void at(uint16_t addr, int8_t step) {
    seq_poll();
    RIA.addr0 = addr;
    RIA.step0 = step;
}

static void put(char c, uint8_t fg, uint8_t bg) {
    RIA.rw0 = c;
    RIA.rw0 = fg;
    RIA.rw0 = bg;
}

void write_cell(uint8_t pat, uint8_t row, uint8_t chan, const PatternCell* cell) {
    xram0_write(get_pattern_xram_addr(pat, row, chan), cell, sizeof(*cell));
}

void read_cell(uint8_t pat, uint8_t row, uint8_t chan, PatternCell* cell) {
    xram0_read(cell, get_pattern_xram_addr(pat, row, chan), sizeof(*cell));
}

static const char note_names[12][3] = {
    "C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-"
};
static const char hex_chars[] = "0123456789ABCDEF";

static void draw_string(uint8_t x, uint8_t y, const char* s, uint8_t fg, uint8_t bg) {
    at(text_addr(x, y), 1);
    while (*s) put(*s++, fg, bg);
}

static void set_text_color(uint8_t x, uint8_t y, uint8_t len, uint8_t fg) {
    at(text_addr(x, y) + 1, 3);
    while (len--) RIA.rw0 = fg;
}

static void put_hex(uint8_t val, uint8_t fg, uint8_t bg) {
    put(hex_chars[val >> 4], fg, bg);
    put(hex_chars[val & 0x0F], fg, bg);
}

static void draw_hex_byte(uint16_t addr, uint8_t val) {
    at(addr, 1);
    put_hex(val, HUD_COL_WHITE, HUD_COL_BG);
}

static void draw_decimal_byte(uint16_t addr, uint8_t val) {
    at(addr, 1);
    put('0' + val / 100, HUD_COL_WHITE, HUD_COL_BG);
    put('0' + val / 10 % 10, HUD_COL_WHITE, HUD_COL_BG);
    put('0' + val % 10, HUD_COL_WHITE, HUD_COL_BG);
}

// Where the playhead shows, if what plays is on the screen
static uint8_t playhead(void) {
    return !seq.is_playing || seq.pattern == cur_pattern ? seq.row : NO_ROW;
}

static void draw_row(uint8_t row) {
    PatternCell cells[9];
    seq_poll();
    xram0_read(cells, get_pattern_xram_addr(cur_pattern, row, 0), sizeof(cells));

    uint8_t bar = row % 4 == 0 ? HUD_COL_BAR : HUD_COL_BG;
    if (row == cur_row) bar = edit_mode ? HUD_COL_EDIT_BAR : HUD_COL_PLAY_BAR;
    bool head = row == playhead();
    Block sel = block_selected();
    bool in_sel = selecting && row >= sel.row0 && row <= sel.row1;

    RIA.addr0 = text_addr(0, row + GRID_SCREEN_OFFSET);
    RIA.step0 = 1;
    put_hex(row, HUD_COL_CYAN, bar);
    put(head ? '>' : ' ', HUD_COL_YELLOW, bar);
    put('|', HUD_COL_WHITE, bar);

    for (uint8_t ch = 0; ch < 9; ch++) {
        const PatternCell* cell = &cells[ch];
        uint8_t bg = in_sel && ch >= sel.ch0 && ch <= sel.ch1 ? HUD_COL_SELECTION : bar;
        if (row == cur_row && ch == cur_channel) bg = edit_mode ? HUD_COL_EDIT_CELL : HUD_COL_PLAY_CELL;

        char a = '.', b = '.', c = '.';
        if (cell->note == 255) {
            a = b = c = '=';
        } else if (cell->note) {
            uint8_t n = cell->note, octave = '0' - 1;
            while (n >= 12) { n -= 12; octave++; }
            a = note_names[n][0];
            b = note_names[n][1];
            c = octave;
        }
        put(a, HUD_COL_WHITE, bg);
        put(b, HUD_COL_WHITE, bg);
        put(c, HUD_COL_WHITE, bg);

        if (!cell->note && !cell->effect) {
            put('.', HUD_COL_DPURPLE, bg);
            put('.', HUD_COL_DPURPLE, bg);
            put('.', HUD_COL_SAGEGREEN, bg);
            put('.', HUD_COL_SAGEGREEN, bg);
        } else if (effect_view_mode) {
            uint8_t hi = cell->effect >> 8;
            put(hex_chars[hi >> 4], HUD_COL_YELLOW, bg);
            put(hex_chars[hi & 0x0F], HUD_COL_ORANGE, bg);
            put_hex((uint8_t)cell->effect, HUD_COL_CYAN, bg);
        } else {
            put_hex(cell->inst, HUD_COL_DPURPLE, bg);
            put_hex(cell->vol, HUD_COL_SAGEGREEN, bg);
        }
        put('|', HUD_COL_WHITE, bar);
    }

    put(' ', HUD_COL_WHITE, bar);
    put(head ? '<' : ' ', HUD_COL_YELLOW, bar);
    put(' ', HUD_COL_WHITE, bar);
    put(' ', HUD_COL_WHITE, bar);
}

static void draw_headers(void) {
    draw_string(0, 27, "RN |  CH 0 |  CH 1 |  CH 2 |  CH 3 |  CH 4 |  CH 5 |  CH 6 |  CH 7 |  CH 8 |",
                HUD_COL_CYAN, HUD_COL_BG);
    set_text_color(6 + cur_channel * 8, 27, 4, HUD_COL_YELLOW);
}

static void draw_cpu_speed(void) {
    uint16_t tenths = (uint16_t)ria_attr_get(RIA_ATTR_PHI2_KHZ) / 100;
    char s[] = "0.0 MHz";
    s[0] += tenths / 10;
    s[2] += tenths % 10;
    draw_string(55, 1, s, HUD_COL_WHITE, HUD_COL_BG);
}

static void draw_ui_dashboard(void) {
    const char* h_line = "+------------------------------------------------------------------------------+";
    const char* h_short = "+-------------------------+-------------------------+";

    // 1. Structural Borders
    draw_string(0, 0, h_line, HUD_COL_DARKGREY, HUD_COL_BG);
    draw_string(0, 2, h_line, HUD_COL_DARKGREY, HUD_COL_BG);
    draw_string(0, 7, h_line, HUD_COL_DARKGREY, HUD_COL_BG);
    draw_string(0, 10, h_short, HUD_COL_DARKGREY, HUD_COL_BG);

    draw_string(0, 1, "|", HUD_COL_DARKGREY, HUD_COL_BG);
    draw_string(79, 1, "|", HUD_COL_DARKGREY, HUD_COL_BG);

    for(uint8_t i=3; i<7; i++) {
        draw_string(0, i, "|", HUD_COL_DARKGREY, HUD_COL_BG);
        draw_string(79, i, "|", HUD_COL_DARKGREY, HUD_COL_BG);
    }

    for(uint8_t i=8; i<11; i++) {
        draw_string(0, i, "|", HUD_COL_DARKGREY, HUD_COL_BG);
        draw_string(52, i, "|", HUD_COL_DARKGREY, HUD_COL_BG);
        draw_string(79, i, "|", HUD_COL_DARKGREY, HUD_COL_BG);
    }
    
    // Vertical dividers for the Op editor
    for(uint8_t i=11; i<19; i++) {
        draw_string(0, i, "|", HUD_COL_DARKGREY, HUD_COL_BG);
        draw_string(26, i, "|", HUD_COL_DARKGREY, HUD_COL_BG);
        draw_string(52, i, "|", HUD_COL_DARKGREY, HUD_COL_BG);
        draw_string(79, i, "|", HUD_COL_DARKGREY, HUD_COL_BG);
    }
    draw_string(0, 19, h_line, HUD_COL_DARKGREY, HUD_COL_BG);

    for(uint8_t i=20; i<26; i++) {
        draw_string(0, i, "|", HUD_COL_DARKGREY, HUD_COL_BG);
        draw_string(79, i, "|", HUD_COL_DARKGREY, HUD_COL_BG);
    }
    draw_string(0, 26, h_line, HUD_COL_DARKGREY, HUD_COL_BG);

    // 2. Static Labels (Rows 1-4)
    draw_string(2, 1, "RP6502 TRACKER v0.95 [ FILE: ", HUD_COL_WHITE, HUD_COL_BG);
    char name[14];
    strncpy(name, base_name(active_filename), 13);
    name[13] = '\0';
    draw_string(31, 1, name, HUD_COL_CYAN, HUD_COL_BG);
    draw_string(31 + 13, 1, " ]", HUD_COL_WHITE, HUD_COL_BG);

    draw_string(50, 1, "CPU: ", HUD_COL_WHITE, HUD_COL_BG);
    draw_cpu_speed();

    draw_string(2, 3, "MODE:[       ] SEQ:                                                REC: ", HUD_COL_CYAN, HUD_COL_BG);
    draw_string(2, 4, "EDIT PAT:                                                          SEQ: ", HUD_COL_CYAN, HUD_COL_BG);
    draw_string(2, 5, "MIDI POLY:                                                         LEN: ", HUD_COL_CYAN, HUD_COL_BG);
    draw_string(2, 6, "REC:                                                               FOL: ", HUD_COL_CYAN, HUD_COL_BG);

    // Instrument Name
    draw_string(2, 8, "INS:    (                  )  VOL:     OCT:   ", HUD_COL_CYAN, HUD_COL_BG);
    
    // BPM Display (below INS:)
    draw_string(2, 9, "BPM:      TKS: 06", HUD_COL_CYAN, HUD_COL_BG);

    // 3. Operator Headers
    draw_string(2, 11, "[ MODULATOR / OP1 ]", HUD_COL_YELLOW, HUD_COL_BG);

    draw_string(4, 13, "MULT/VIB:", HUD_COL_CYAN, HUD_COL_BG);
    draw_string(4, 14, "KSL/LEV:", HUD_COL_CYAN, HUD_COL_BG);
    draw_string(4, 15, "ATT/DEC:", HUD_COL_CYAN, HUD_COL_BG);
    draw_string(4, 16, "SUS/REL", HUD_COL_CYAN, HUD_COL_BG);
    draw_string(4, 17, "WAVE:", HUD_COL_CYAN, HUD_COL_BG);
    draw_string(4, 18, "FEEDBACK:", HUD_COL_CYAN, HUD_COL_BG);

    draw_string(28, 11, "[ CARRIER / OP2 ]", HUD_COL_YELLOW, HUD_COL_BG);

    draw_string(30, 13, "MULT/VIB:", HUD_COL_CYAN, HUD_COL_BG);
    draw_string(30, 14, "KSL/LEV:", HUD_COL_CYAN, HUD_COL_BG);
    draw_string(30, 15, "ATT/DEC:", HUD_COL_CYAN, HUD_COL_BG);
    draw_string(30, 16, "SUS/REL", HUD_COL_CYAN, HUD_COL_BG);
    draw_string(30, 17, "WAVE:", HUD_COL_CYAN, HUD_COL_BG);

    draw_string(55, 8, "[ CHANNEL METERS ]", HUD_COL_YELLOW, HUD_COL_BG);

    // 4. Cheatsheet & System Info (New Space)

    // Row 20: Title
    draw_string(1, 20, "[ COMMAND CHEATSHEET ]", HUD_COL_YELLOW, HUD_COL_BG);

    // Row 21: Navigation & Performance    
    //                0         1         2         3         4         5         6         7         8
    //                012345678901234567890123456789012345678901234567890123456789012345678901234567890
    draw_string(2, 21, "Octave  : F1/F2   Pattern   : F9/10    Effect Mode: /        Kill Notes : ESC", HUD_COL_CYAN, HUD_COL_BG);
    // Row 22: Editing & Tools
    draw_string(2, 22, "Inst    : F3/F4   Sequence  : F11/12   Vol/Effect : [ / ]    Follow Me  : F6 ", HUD_COL_CYAN, HUD_COL_BG);
    // Row 23: Tools & Effects
    draw_string(2, 23, "Pick Ins: F5      Transpose : - / =    Effect Par : ; / '    Tempo      : F7", HUD_COL_CYAN, HUD_COL_BG);
    // Row 24: Transport & Files
    draw_string(2, 24, "Play    : Enter   Copy/Paste: Ctrl+C/V Save/Load  : Ctrl+S/O Undo/Redo  : ^Z/Y", HUD_COL_CYAN, HUD_COL_BG);
    // Row 25: Mode & Safety
    draw_string(2, 25, "Record  : Space   Song Mode : F8       Quit       : Ctrl+Q   Select     : ^A  ", HUD_COL_CYAN, HUD_COL_BG);

    // Highlight the KEYS in White
    for (uint8_t r = 21; r <= 25; r++) {
        // Col 1 Keys (starts at 12)
        set_text_color(12, r, 5, HUD_COL_WHITE); 
        // Col 2 Keys (starts at 32)
        set_text_color(32, r, 8, HUD_COL_WHITE);
        // Col 3 Keys (starts at 53)
        set_text_color(54, r, 8, HUD_COL_WHITE);
        set_text_color(76, r, 3, HUD_COL_WHITE);
    }
    
}

static void draw_status(void) {
    // --- Row 3: Brush Info ---
    // Mode: PATTERN (Green) or SONG (Yellow)
    draw_string(8, 3, is_song_mode ? "SONG   " : "PATTERN", is_song_mode ? HUD_COL_YELLOW : HUD_COL_GREEN, HUD_COL_BG);
    
    // Octave & Instrument ID
    draw_hex_byte(text_addr(46, 8), current_octave);
    draw_hex_byte(text_addr(7, 8), current_instrument);
    
    // Instrument Name (Clear 18 chars, then draw)
    draw_string(11, 8, "                  ", HUD_COL_WHITE, HUD_COL_BG);
    draw_string(11, 8, patch_names[current_instrument], HUD_COL_WHITE, HUD_COL_BG);
    
    // Global Brush Volume (00-3F)
    draw_hex_byte(text_addr(37, 8), current_volume);
    
    // BPM Value (row 9, col 7-9) - Display in DECIMAL
    draw_decimal_byte(text_addr(7, 9), seq.bpm);
    
    // Record State: ON (Red) or OFF (Green)
    draw_string(74, 3, edit_mode ? "ON " : "OFF", edit_mode ? HUD_COL_RED : HUD_COL_GREEN, HUD_COL_BG);

    // --- Row 4: Pattern & Sequence ---
    // The pattern currently being edited (F9/F10)
    draw_hex_byte(text_addr(12, 4), cur_pattern);
        
    // Total Song Length and Sequencer Status
    draw_hex_byte(text_addr(74, 5), (uint8_t)song_length);
    draw_string(74, 4, seq.is_playing ? "PLAY" : "STOP", seq.is_playing ? HUD_COL_GREEN : HUD_COL_RED, HUD_COL_BG);

    // Follow Mode: ON (Green) or OFF (Red)
    draw_string(74, 6, is_follow_mode ? "ON " : "OFF", is_follow_mode ? HUD_COL_GREEN : HUD_COL_RED, HUD_COL_BG);

    // MIDI Polyphonic Mode: ON (Green) or OFF (Red) (Row 5, col 13)
    draw_string(13, 5, midi_polyphonic ? "ON " : "OFF", midi_polyphonic ? HUD_COL_GREEN : HUD_COL_RED, HUD_COL_BG);

    // Record Method: APP (Cyan) or OVR (Magenta) (Row 6, col 7)
    draw_string(7, 6, record_overwrite ? "OVR" : "APP", record_overwrite ? HUD_COL_MAGENTA : HUD_COL_CYAN, HUD_COL_BG);
}

static void draw_operators(void) {
    const OPL_Patch* p = &active_patch;
    // --- Row 8-12: Operator 1 (Modulator) ---
    draw_hex_byte(text_addr(15, 13), p->m_ave);
    draw_hex_byte(text_addr(15, 14), p->m_ksl);
    draw_hex_byte(text_addr(15, 15), p->m_atdec);
    draw_hex_byte(text_addr(15, 16), p->m_susrel);
    draw_hex_byte(text_addr(15, 17), p->m_wave);
    
    // --- Row 8-12: Operator 2 (Carrier) ---
    draw_hex_byte(text_addr(42, 13), p->c_ave);
    draw_hex_byte(text_addr(42, 14), p->c_ksl);
    draw_hex_byte(text_addr(42, 15), p->c_atdec);
    draw_hex_byte(text_addr(42, 16), p->c_susrel);
    draw_hex_byte(text_addr(42, 17), p->c_wave);

    // --- Row 13: Global FM Parameters ---
    draw_hex_byte(text_addr(15, 18), p->feedback);
    
    // Connection type display (Bit 0 of Feedback register)
    bool additive = (p->feedback & 0x01);
    draw_string(18, 18, additive ? "(ADD)" : "(FM) ", 
                HUD_COL_DPURPLE, HUD_COL_BG);
}

// 64 slots, in 4 rows of 16
static void draw_order(void) {
    for (uint8_t y = 0; y < 4; y++) {
        uint8_t slots[16];
        seq_poll();
        xram0_read(slots, ORDER_LIST_XRAM + y * 16, sizeof(slots));
        RIA.addr0 = text_addr(21, 3 + y);
        RIA.step0 = 1;
        for (uint8_t x = 0; x < 16; x++) {
            uint8_t i = y * 16 + x;
            if (i >= song_length) {
                put('.', HUD_COL_DARKGREY, HUD_COL_BG);
                put('.', HUD_COL_DARKGREY, HUD_COL_BG);
            } else if (i == cur_order_idx) {
                put_hex(slots[x], HUD_COL_YELLOW, edit_mode ? HUD_COL_EDIT_CELL : HUD_COL_PLAY_CELL);
            } else {
                // What plays, if that's somewhere else
                bool playing = seq.is_playing && is_song_mode && i == seq.order;
                put_hex(slots[x], playing ? HUD_COL_GREEN : HUD_COL_WHITE, HUD_COL_BG);
            }
            put(' ', HUD_COL_WHITE, HUD_COL_BG);
        }
    }
}

#define DIALOG_X 20
#define DIALOG_Y 10
#define DIALOG_WIDTH 36

// A line of it: text in a field between the sides
static void draw_dialog_line(uint8_t y, const char* text, uint8_t fg, uint8_t bg) {
    at(text_addr(DIALOG_X, y), 1);
    put('|', HUD_COL_WHITE, HUD_COL_BLUE);
    put(' ', HUD_COL_WHITE, HUD_COL_BLUE);
    for (uint8_t i = 0; i < DIALOG_WIDTH - 4; i++) put(*text ? *text++ : ' ', fg, bg);
    put(' ', HUD_COL_WHITE, HUD_COL_BLUE);
    put('|', HUD_COL_WHITE, HUD_COL_BLUE);
}

static void draw_save_dialog(void) {
    static const char edge[] = "+----------------------------------+";
    draw_string(DIALOG_X, DIALOG_Y, edge, HUD_COL_WHITE, HUD_COL_BLUE);
    draw_dialog_line(DIALOG_Y + 1, "SAVE AS (8.3 FORMAT):", HUD_COL_WHITE, HUD_COL_BLUE);
    draw_dialog_line(DIALOG_Y + 2, dialog_buffer, HUD_COL_YELLOW, HUD_COL_BG);
    draw_dialog_line(DIALOG_Y + 3, "[ENTER] CONFIRM    [ESC] CANCEL", HUD_COL_WHITE, HUD_COL_BLUE);
    draw_string(DIALOG_X, DIALOG_Y + 4, edge, HUD_COL_WHITE, HUD_COL_BLUE);
}

static void draw_unsaved_dialog(void) {
    static const char edge[] = "+----------------------------------+";
    draw_string(DIALOG_X, DIALOG_Y, edge, HUD_COL_WHITE, HUD_COL_BLUE);
    draw_dialog_line(DIALOG_Y + 1, "THE SONG HAS UNSAVED CHANGES", HUD_COL_YELLOW, HUD_COL_BLUE);
    draw_dialog_line(DIALOG_Y + 2, "", HUD_COL_WHITE, HUD_COL_BLUE);
    draw_dialog_line(DIALOG_Y + 3, "[S] SAVE [D] DISCARD [ESC] BACK", HUD_COL_WHITE, HUD_COL_BLUE);
    draw_string(DIALOG_X, DIALOG_Y + 4, edge, HUD_COL_WHITE, HUD_COL_BLUE);
}

static void draw_load_dialog(void) {
    static const char edge[] = "+----------------------------------+";
    draw_string(DIALOG_X, DIALOG_Y, edge, HUD_COL_WHITE, HUD_COL_BLUE);
    // The end of a long path says more than its beginning
    size_t length = strlen(files_path);
    draw_dialog_line(DIALOG_Y + 1, files_path + (length > DIALOG_WIDTH - 4 ? length - (DIALOG_WIDTH - 4) : 0), HUD_COL_WHITE, HUD_COL_BLUE);
    for (uint8_t i = 0; i < FILES_SHOWN; i++) {
        uint8_t n = files_top + i;
        char line[DIALOG_WIDTH - 3];
        line[0] = '\0';
        uint8_t fg = HUD_COL_WHITE;
        if (n < files_count) {
            strncpy(line, files_name(n), sizeof(line) - 2);
            line[sizeof(line) - 2] = '\0';
            if (files_is_folder(n)) {
                strcat(line, "/");
                fg = HUD_COL_CYAN;
            }
        } else if (i == 0) {
            strcpy(line, "NO SONGS HERE");
        }
        bool here = n < files_count && n == files_at;
        draw_dialog_line(DIALOG_Y + 2 + i, line, here ? HUD_COL_YELLOW : fg, here ? HUD_COL_PLAY_CELL : HUD_COL_BG);
    }
    draw_dialog_line(DIALOG_Y + 2 + FILES_SHOWN, files_typed[0] ? files_typed : "[ENTER] LOAD  [ESC] CANCEL",
                     files_typed[0] ? HUD_COL_YELLOW : HUD_COL_WHITE, HUD_COL_BLUE);
    draw_string(DIALOG_X, DIALOG_Y + 3 + FILES_SHOWN, edge, HUD_COL_WHITE, HUD_COL_BLUE);
}

static void draw_dialog(void) {
    if (dialog == DIALOG_SAVE) draw_save_dialog();
    else if (dialog == DIALOG_LOAD) draw_load_dialog();
    else draw_unsaved_dialog();
}

static uint8_t meter_shown[9]; // Blocks, and one

static void draw_message(void) {
    draw_string(64, 1, "              ", HUD_COL_WHITE, HUD_COL_BG);
    draw_string(64, 1, message, HUD_COL_YELLOW, HUD_COL_BG);
}

static void draw_frame(void) {
    for (uint8_t y = 0; y < GRID_SCREEN_OFFSET; y++) {
        at(text_addr(0, y), 1);
        for (uint8_t x = 0; x < 80; x++) put(' ', HUD_COL_WHITE, HUD_COL_BG);
    }
    draw_ui_dashboard();
    for (uint8_t i = 0; i < 9; i++) meter_shown[i] = 0;
}

// Every frame. The meters fall, and are drawn only where that shows
void update_meters(void) {
    for (uint8_t i = 0; i < 9; i++) {
        if (ch_peaks[i] > 1) ch_peaks[i] -= 2;
        uint8_t blocks = ch_peaks[i] / 6;
        if (meter_shown[i] == blocks + 1) continue;
        meter_shown[i] = blocks + 1;
        at(text_addr(57, 10 + i), 1);
        put('C', HUD_COL_CYAN, HUD_COL_BG);
        put('H', HUD_COL_CYAN, HUD_COL_BG);
        put('0' + i, HUD_COL_WHITE, HUD_COL_BG);
        put(' ', HUD_COL_WHITE, HUD_COL_BG);
        put('[', HUD_COL_CYAN, HUD_COL_BG);
        for (uint8_t b = 0; b < 10; b++) {
            if (b < blocks) put('#', HUD_COL_GREEN, HUD_COL_BG);
            else put('.', HUD_COL_DARKGREY, HUD_COL_BG);
        }
        put(']', HUD_COL_CYAN, HUD_COL_BG);
    }
    if (message_time && --message_time == 0) {
        message = "";
        dirty |= DIRTY_MESSAGE;
    }
}

void render_row(uint8_t row) {
    row_dirty[row] = true;
}

void render_grid(void) {
    for (uint8_t i = 0; i < 32; i++) row_dirty[i] = true;
}

void update_dashboard(void) {
    dirty |= DIRTY_VALUES | DIRTY_OPERATORS | DIRTY_ORDER;
}

void update_dialog(void) {
    dirty |= DIRTY_DIALOG;
}

void refresh_all_ui(void) {
    dirty = 0xFF;
    render_grid();
}

void draw_status_message(const char* msg) {
    message = msg;
    message_time = 180;
    dirty |= DIRTY_MESSAGE;
}

// Follows the music and the cursor: what isn't as it was last time has to be drawn
static void sync(void) {
    static uint8_t row, channel, pattern, order, head, seq_order;
    static bool edit, effects, playing;

    static bool following, selected;
    static Block shown;

    bool follow = seq.is_playing && is_follow_mode && !selecting;
    if (follow) {
        cur_row = seq.row;
        if (is_song_mode && (seq.order != seq_order || !following)) {
            cur_order_idx = seq.order;
            cur_pattern = seq.pattern;
        }
    }
    following = follow;

    Block sel = block_selected();
    if (selecting != selected || (selecting && memcmp(&sel, &shown, sizeof(sel)) != 0)) {
        for (uint8_t i = 0; i < 32; i++)
            if ((selected && i >= shown.row0 && i <= shown.row1) || (selecting && i >= sel.row0 && i <= sel.row1)) render_row(i);
        selected = selecting;
        shown = sel;
    }

    if (cur_pattern != pattern || effect_view_mode != effects) {
        pattern = cur_pattern;
        effects = effect_view_mode;
        render_grid();
        dirty |= DIRTY_VALUES;
    }
    if (cur_channel != channel) {
        channel = cur_channel;
        render_row(cur_row);
        dirty |= DIRTY_HEADERS;
    }
    if (edit_mode != edit) {
        edit = edit_mode;
        render_row(cur_row);
        dirty |= DIRTY_VALUES | DIRTY_ORDER;
    }
    if (cur_row != row) {
        render_row(row);
        row = cur_row;
        render_row(row);
    }
    uint8_t now = playhead();
    if (now != head) {
        if (head != NO_ROW) render_row(head);
        if (now != NO_ROW) render_row(now);
        head = now;
    }
    if (seq.is_playing != playing) {
        playing = seq.is_playing;
        dirty |= DIRTY_VALUES | DIRTY_ORDER;
    }
    if (cur_order_idx != order || seq.order != seq_order) {
        order = cur_order_idx;
        seq_order = seq.order;
        dirty |= DIRTY_ORDER;
    }
}

static bool take(uint8_t bit) {
    if (!(dirty & bit)) return false;
    dirty &= ~bit;
    return true;
}

void screen_draw(void) {
    static uint8_t next;

    sync();

    if (take(DIRTY_FRAME)) draw_frame();
    else if (row_dirty[cur_row]) { row_dirty[cur_row] = false; draw_row(cur_row); }
    else if (take(DIRTY_HEADERS)) draw_headers();
    else if (take(DIRTY_MESSAGE)) draw_message();
    else if (take(DIRTY_ORDER)) draw_order();
    else if (take(DIRTY_VALUES)) draw_status();
    else if (take(DIRTY_OPERATORS)) {
        draw_operators();
        if (is_dialog_active) dirty |= DIRTY_DIALOG; // It lies over them
    }
    else if (take(DIRTY_DIALOG)) { if (is_dialog_active) draw_dialog(); }
    else {
        for (uint8_t i = 0; i < 32; i++) {
            uint8_t row = next;
            next = (next + 1) & 31;
            if (row_dirty[row]) {
                row_dirty[row] = false;
                draw_row(row);
                return;
            }
        }
        next = 0;
    }
}

void init_graphics(void) {
    xregn(1, 0, 0, 1, 3); // 640x480
    static const struct {
        bool x_wrap, y_wrap;
        int16_t x_pos_px, y_pos_px, width_chars, height_chars;
        uint16_t xram_data_ptr, xram_palette_ptr, xram_font_ptr;
    } config = {false, false, 0, 0, MESSAGE_WIDTH, MESSAGE_HEIGHT, TEXT_ADDR, 0xFFFF, 0xFFFF};
    _Static_assert(sizeof(config) == 16, "mode 1's configuration");
    xram0_write(TEXT_CONFIG, &config, sizeof(config));
    xram0_set(TEXT_ADDR, 0, MESSAGE_LENGTH * BYTES_PER_CHAR);
    xregn(1, 0, 1, 4, 1, 3, TEXT_CONFIG, 2); // Text, 8-bit colours
    refresh_all_ui();
}
