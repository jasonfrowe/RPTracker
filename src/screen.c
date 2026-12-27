#include <rp6502.h>
#include <string.h>
#include "screen.h"
#include "block.h"
#include "constants.h"
#include "files.h"
#include "instruments.h"
#include "patch.h"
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

// Of code page 437, and the other ones have them too
#define CH_DASH   '\xC4'
#define CH_BAR    '\xB3'
#define CH_BLOCK  '\xFE'
#define CH_EMPTY  '\xFA'
#define CH_PLAY   '\x10'

static void draw_string(uint8_t x, uint8_t y, const char* s, uint8_t fg, uint8_t bg) {
    at(text_addr(x, y), 1);
    while (*s) put(*s++, fg, bg);
}

static void draw_edge(uint8_t x, uint8_t y, uint8_t width, bool top, uint8_t fg, uint8_t bg) {
    at(text_addr(x, y), 1);
    put(top ? '\xDA' : '\xC0', fg, bg);
    for (uint8_t i = 2; i < width; i++) put(CH_DASH, fg, bg);
    put(top ? '\xBF' : '\xD9', fg, bg);
}

static void draw_box(uint8_t x, uint8_t y, uint8_t width, uint8_t height, const char* title) {
    draw_edge(x, y, width, true, HUD_COL_LINE, HUD_COL_BG);
    draw_edge(x, y + height - 1, width, false, HUD_COL_LINE, HUD_COL_BG);
    for (uint8_t i = 1; i < height - 1; i++) {
        at(text_addr(x, y + i), 1);
        put(CH_BAR, HUD_COL_LINE, HUD_COL_BG);
        at(text_addr(x + width - 1, y + i), 1);
        put(CH_BAR, HUD_COL_LINE, HUD_COL_BG);
    }
    draw_string(x + 2, y, title, HUD_COL_HEAD, HUD_COL_BG);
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

    uint8_t bar = row % 4 == 0 ? HUD_COL_STRIPE : HUD_COL_BG;
    if (row == cur_row) bar = edit_mode ? HUD_COL_EDIT_BAR : HUD_COL_PLAY_BAR;
    bool head = row == playhead();
    Block sel = block_selected();
    bool in_sel = selecting && row >= sel.row0 && row <= sel.row1;

    RIA.addr0 = text_addr(0, row + GRID_SCREEN_OFFSET);
    RIA.step0 = 1;
    put_hex(row, row == cur_row ? HUD_COL_WHITE : row % 4 == 0 ? HUD_COL_LABEL : HUD_COL_ROW, bar);
    put(head ? CH_PLAY : ' ', HUD_COL_YELLOW, bar);
    put(CH_BAR, HUD_COL_LINE, bar);

    for (uint8_t ch = 0; ch < 9; ch++) {
        const PatternCell* cell = &cells[ch];
        uint8_t bg = in_sel && ch >= sel.ch0 && ch <= sel.ch1 ? HUD_COL_SELECTION : bar;
        if (row == cur_row && ch == cur_channel) bg = edit_mode ? HUD_COL_EDIT_CELL : HUD_COL_PLAY_CELL;

        char a = CH_EMPTY, b = CH_EMPTY, c = CH_EMPTY;
        uint8_t fg = cell->note ? HUD_COL_WHITE : HUD_COL_DIM;
        if (cell->note == 255) {
            a = b = c = '=';
        } else if (cell->note) {
            uint8_t n = cell->note, octave = '0' - 1;
            while (n >= 12) { n -= 12; octave++; }
            a = note_names[n][0];
            b = note_names[n][1];
            c = octave;
        }
        put(a, fg, bg);
        put(b, fg, bg);
        put(c, fg, bg);

        if (effect_typing && row == cur_row && ch == cur_channel) {
            // The digit that's next stands out
            uint16_t effect = cell->effect;
            for (uint8_t i = 0; i < 4; i++, effect <<= 4) {
                char d = hex_chars[effect >> 12];
                if (i == effect_digit) put(d, HUD_COL_BG, HUD_COL_WHITE);
                else put(d, HUD_COL_YELLOW, bg);
            }
        } else if (!cell->effect && (!cell->note || effect_view_mode)) {
            for (uint8_t i = 0; i < 4; i++) put(CH_EMPTY, HUD_COL_DIM, bg);
        } else if (effect_view_mode) {
            uint8_t hi = cell->effect >> 8;
            put(hex_chars[hi >> 4], HUD_COL_YELLOW, bg);
            put(hex_chars[hi & 0x0F], HUD_COL_ORANGE, bg);
            put_hex((uint8_t)cell->effect, HUD_COL_CYAN, bg);
        } else {
            put_hex(cell->inst, HUD_COL_INST, bg);
            put_hex(cell->vol, HUD_COL_VOL, bg);
        }
        put(CH_BAR, HUD_COL_LINE, bar);
    }
    for (uint8_t i = 0; i < 4; i++) put(' ', HUD_COL_WHITE, bar);
}

static void draw_headers(void) {
    at(text_addr(0, 27), 1);
    for (uint8_t i = 0; i < 80; i++) put(' ', HUD_COL_LABEL, HUD_COL_STRIP);
    for (uint8_t ch = 0; ch < 9; ch++) {
        char name[] = "CH 0";
        name[3] += ch;
        draw_string(5 + ch * 8, 27, name, ch == cur_channel ? HUD_COL_HEAD : HUD_COL_LABEL, HUD_COL_STRIP);
    }
}

static void draw_cpu_speed(void) {
    uint16_t tenths = (uint16_t)ria_attr_get(RIA_ATTR_PHI2_KHZ) / 100;
    char s[] = "0.0 MHz";
    s[0] += tenths / 10;
    s[2] += tenths % 10;
    draw_string(72, 0, s, HUD_COL_LABEL, HUD_COL_STRIP);
}

#define PATCH_Y  10
#define METER_X  60
#define METER_Y  8
#define METER_WIDTH 18

static uint8_t patch_column(uint8_t x) {
    static const uint8_t columns[4] = {2, 15, 29, 42};
    return columns[x];
}

// Keys end where what they do begins
static void draw_keys(void) {
    static const char* const heads[4] = {"PLAY", "NOTES", "GRID", "SONG"};
    static const char* const keys[4][6][2] = {
        {{"Enter", "Play/pause"}, {"F8", "Song mode"}, {"F6", "Follow"}, {"F7", "Tempo"}, {"Esc", "Silence"}, {"Tab", "Instrument"}},
        {{"Space", "Record"}, {"F1 F2", "Octave"}, {"F3 F4", "Instrument"}, {"F5", "Pick inst."}, {"[ ]", "Volume"}, {"- =", "Transpose"}},
        {{"S+Arrow", "Select"}, {"^C ^V", "Copy/paste"}, {"^Z ^Y", "Undo/redo"}, {"^I ^D", "Rows"}, {"/", "Effects"}, {"\\", "Type effect"}},
        {{"F9 F10", "Pattern"}, {"F11 F12", "Sequence"}, {"^O ^S", "Load/save"}, {"^E", "Export"}, {"^P", "MIDI poly"}, {"^Q", "Quit"}},
    };
    draw_box(0, 18, 80, 9, " KEYS ");
    for (uint8_t i = 0; i < 4; i++) {
        uint8_t x = 10 + i * 20;
        draw_string(x, 19, heads[i], HUD_COL_HEAD, HUD_COL_BG);
        for (uint8_t j = 0; j < 6; j++) {
            const char* key = keys[i][j][0];
            draw_string(x - 1 - strlen(key), 20 + j, key, HUD_COL_WHITE, HUD_COL_BG);
            draw_string(x, 20 + j, keys[i][j][1], HUD_COL_LABEL, HUD_COL_BG);
        }
    }
}

// All that stays as it is
static void draw_ui_dashboard(void) {
    at(text_addr(0, 0), 1);
    for (uint8_t i = 0; i < 80; i++) put(' ', HUD_COL_WHITE, HUD_COL_STRIP);
    draw_string(1, 0, "RPTracker", HUD_COL_HEAD, HUD_COL_STRIP);
    draw_string(11, 0, "0.96", HUD_COL_LABEL, HUD_COL_STRIP);
    char name[14];
    strncpy(name, base_name(active_filename), 13);
    name[13] = '\0';
    draw_string(17, 0, name, HUD_COL_WHITE, HUD_COL_STRIP);
    draw_cpu_speed();

    draw_box(0, 1, 55, 6, " SEQUENCE ");

    draw_box(55, 1, 25, 6, " SONG ");
    draw_string(57, 3, "PATTERN     LEN", HUD_COL_LABEL, HUD_COL_BG);
    draw_string(57, 4, "BPM         POLY", HUD_COL_LABEL, HUD_COL_BG);
    draw_string(57, 5, "FOLLOW      TKS  06", HUD_COL_LABEL, HUD_COL_BG);

    draw_box(0, 7, 55, 11, "");
    draw_string(32, 8, "VOLUME     OCTAVE", HUD_COL_LABEL, HUD_COL_BG);
    draw_string(2, 9, "MODULATOR", HUD_COL_HEAD, HUD_COL_BG);
    draw_string(29, 9, "CARRIER", HUD_COL_HEAD, HUD_COL_BG);
    for (uint8_t y = 0; y < PATCH_ROWS; y++)
        for (uint8_t x = 0; x < (y == PATCH_ROWS - 1 ? 2 : 4); x++)
            draw_string(patch_column(x), PATCH_Y + y, patch_label(x, y), HUD_COL_LABEL, HUD_COL_BG);

    draw_box(55, 7, 25, 11, " LEVELS ");
    for (uint8_t i = 0; i < 9; i++) {
        at(text_addr(METER_X - 2, METER_Y + i), 1);
        put('0' + i, HUD_COL_LABEL, HUD_COL_BG);
        put(' ', HUD_COL_LABEL, HUD_COL_BG);
        for (uint8_t b = 0; b < METER_WIDTH; b++) put(CH_BLOCK, HUD_COL_STRIP, HUD_COL_BG);
    }

    draw_keys();
}

static void draw_switch(uint8_t x, uint8_t y, bool on) {
    draw_string(x, y, on ? "ON " : "OFF", on ? HUD_COL_GREEN : HUD_COL_DIM, HUD_COL_BG);
}

static void draw_status(void) {
    draw_string(48, 0, edit_mode ? "\xFE REC ON " : "\xFE REC OFF", edit_mode ? HUD_COL_RED : HUD_COL_DIM, HUD_COL_STRIP);
    draw_string(59, 0, record_overwrite ? "OVERWRITE" : "APPEND   ", record_overwrite ? HUD_COL_MAGENTA : HUD_COL_LABEL, HUD_COL_STRIP);

    draw_string(57, 2, seq.is_playing ? "\x10 PLAYING" : "\xFE STOPPED", seq.is_playing ? HUD_COL_GREEN : HUD_COL_DIM, HUD_COL_BG);
    draw_string(69, 2, is_song_mode ? "SONG   " : "PATTERN", is_song_mode ? HUD_COL_YELLOW : HUD_COL_WHITE, HUD_COL_BG);
    draw_hex_byte(text_addr(65, 3), cur_pattern);
    draw_hex_byte(text_addr(74, 3), (uint8_t)song_length);
    draw_decimal_byte(text_addr(65, 4), seq.bpm);
    draw_switch(74, 4, midi_polyphonic);
    draw_switch(65, 5, is_follow_mode);

    draw_hex_byte(text_addr(2, 8), current_instrument);
    draw_string(5, 8, "                  ", HUD_COL_WHITE, HUD_COL_BG);
    draw_string(5, 8, patch_names[current_instrument], HUD_COL_WHITE, HUD_COL_BG);
    draw_hex_byte(text_addr(39, 8), current_volume);
    at(text_addr(50, 8), 1);
    put('0' + current_octave, HUD_COL_WHITE, HUD_COL_BG);
}

static void draw_operators(void) {
    draw_edge(0, 7, 55, true, patch_editing ? HUD_COL_GREEN : HUD_COL_LINE, HUD_COL_BG);
    if (patch_editing) draw_string(2, 7, " INSTRUMENT: Arrows, - = change, Del reset, Tab ends ", HUD_COL_GREEN, HUD_COL_BG);
    else draw_string(2, 7, " INSTRUMENT ", HUD_COL_HEAD, HUD_COL_BG);

    for (uint8_t y = 0; y < PATCH_ROWS; y++) {
        for (uint8_t x = 0; x < (y == PATCH_ROWS - 1 ? 2 : 4); x++) {
            bool here = patch_editing && x == patch_x && y == patch_y;
            const char* value = patch_value(x, y);
            draw_string(patch_column(x) + 8, PATCH_Y + y, value, strcmp(value, "OFF ") ? HUD_COL_WHITE : HUD_COL_DIM,
                        here ? HUD_COL_PLAY_CELL : HUD_COL_BG);
        }
    }
}

// 64 slots, in 4 rows of 16
static void draw_order(void) {
    for (uint8_t y = 0; y < 4; y++) {
        uint8_t slots[16];
        seq_poll();
        xram0_read(slots, ORDER_LIST_XRAM + y * 16, sizeof(slots));
        RIA.addr0 = text_addr(3, 2 + y);
        RIA.step0 = 1;
        for (uint8_t x = 0; x < 16; x++) {
            uint8_t i = y * 16 + x;
            if (i >= song_length) {
                put(CH_EMPTY, HUD_COL_DIM, HUD_COL_BG);
                put(CH_EMPTY, HUD_COL_DIM, HUD_COL_BG);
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
    put(CH_BAR, HUD_COL_LABEL, HUD_COL_STRIP);
    put(' ', HUD_COL_WHITE, HUD_COL_STRIP);
    for (uint8_t i = 0; i < DIALOG_WIDTH - 4; i++) put(*text ? *text++ : ' ', fg, bg);
    put(' ', HUD_COL_WHITE, HUD_COL_STRIP);
    put(CH_BAR, HUD_COL_LABEL, HUD_COL_STRIP);
}

static void draw_save_dialog(void) {
    draw_edge(DIALOG_X, DIALOG_Y, DIALOG_WIDTH, true, HUD_COL_LABEL, HUD_COL_STRIP);
    draw_dialog_line(DIALOG_Y + 1, "SAVE AS (8.3 FORMAT):", HUD_COL_WHITE, HUD_COL_STRIP);
    draw_dialog_line(DIALOG_Y + 2, dialog_buffer, HUD_COL_YELLOW, HUD_COL_BG);
    draw_dialog_line(DIALOG_Y + 3, "[ENTER] CONFIRM    [ESC] CANCEL", HUD_COL_WHITE, HUD_COL_STRIP);
    draw_edge(DIALOG_X, DIALOG_Y + 4, DIALOG_WIDTH, false, HUD_COL_LABEL, HUD_COL_STRIP);
}

static void draw_unsaved_dialog(void) {
    draw_edge(DIALOG_X, DIALOG_Y, DIALOG_WIDTH, true, HUD_COL_LABEL, HUD_COL_STRIP);
    draw_dialog_line(DIALOG_Y + 1, "THE SONG HAS UNSAVED CHANGES", HUD_COL_YELLOW, HUD_COL_STRIP);
    draw_dialog_line(DIALOG_Y + 2, "", HUD_COL_WHITE, HUD_COL_STRIP);
    draw_dialog_line(DIALOG_Y + 3, "[S] SAVE [D] DISCARD [ESC] BACK", HUD_COL_WHITE, HUD_COL_STRIP);
    draw_edge(DIALOG_X, DIALOG_Y + 4, DIALOG_WIDTH, false, HUD_COL_LABEL, HUD_COL_STRIP);
}

static void draw_load_dialog(void) {
    draw_edge(DIALOG_X, DIALOG_Y, DIALOG_WIDTH, true, HUD_COL_LABEL, HUD_COL_STRIP);
    // The end of a long path says more than its beginning
    size_t length = strlen(files_path);
    draw_dialog_line(DIALOG_Y + 1, files_path + (length > DIALOG_WIDTH - 4 ? length - (DIALOG_WIDTH - 4) : 0), HUD_COL_WHITE, HUD_COL_STRIP);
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
                fg = HUD_COL_LABEL;
            }
        } else if (i == 0) {
            strcpy(line, "NO SONGS HERE");
        }
        bool here = n < files_count && n == files_at;
        draw_dialog_line(DIALOG_Y + 2 + i, line, here ? HUD_COL_YELLOW : fg, here ? HUD_COL_PLAY_CELL : HUD_COL_BG);
    }
    draw_dialog_line(DIALOG_Y + 2 + FILES_SHOWN, files_typed[0] ? files_typed : "[ENTER] LOAD  [ESC] CANCEL",
                     files_typed[0] ? HUD_COL_YELLOW : HUD_COL_WHITE, HUD_COL_STRIP);
    draw_edge(DIALOG_X, DIALOG_Y + 3 + FILES_SHOWN, DIALOG_WIDTH, false, HUD_COL_LABEL, HUD_COL_STRIP);
}

static void draw_dialog(void) {
    if (dialog == DIALOG_SAVE) draw_save_dialog();
    else if (dialog == DIALOG_LOAD) draw_load_dialog();
    else draw_unsaved_dialog();
}

static uint8_t meter_shown[9]; // Blocks

static void draw_message(void) {
    draw_string(32, 0, "              ", HUD_COL_WHITE, HUD_COL_STRIP);
    draw_string(32, 0, message, HUD_COL_YELLOW, HUD_COL_STRIP);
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
        uint8_t blocks = ch_peaks[i] * 2 / 7, shown = meter_shown[i];
        if (blocks == shown) continue;
        meter_shown[i] = blocks;
        // Only those that differ
        uint8_t from = blocks < shown ? blocks : shown, to = blocks < shown ? shown : blocks;
        at(text_addr(METER_X + from, METER_Y + i), 1);
        for (uint8_t b = from; b < to; b++)
            put(CH_BLOCK, b >= blocks ? HUD_COL_STRIP : b < 12 ? HUD_COL_GREEN : b < 16 ? HUD_COL_YELLOW : HUD_COL_RED, HUD_COL_BG);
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

    bool follow = seq.is_playing && is_follow_mode && !selecting && !effect_typing;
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
