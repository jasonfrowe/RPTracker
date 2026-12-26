#ifndef SONG_H
#define SONG_H

#include <stdbool.h>
#include <stdint.h>

#define ORDER_LIST_XRAM 0xB400 // 32 patterns × 1440 bytes = 0xB400
#define MAX_ORDERS 256
#define MAX_ORDERS_USER 64

extern uint8_t cur_order_idx;  // The slot being edited
extern uint16_t song_length;
extern bool is_song_mode;
extern char active_filename[64];

extern bool is_dialog_active;
extern enum Dialog { DIALOG_SAVE, DIALOG_LOAD, DIALOG_UNSAVED } dialog;
extern bool settings_changed;  // The BPM or an instrument, which undo doesn't have
extern char dialog_buffer[13];

uint8_t read_order_xram(uint8_t index);
void write_order_xram(uint8_t index, uint8_t pattern_id);

void open_dialog(enum Dialog which);
void ask_load(void);           // These two ask first if there's something to lose
void ask_quit(void);
void dialog_keys(void);        // Every frame, while it's there

const char* base_name(const char* path);
void load_song(const char* filename);
bool save_song(const char* filename);

#endif // SONG_H
