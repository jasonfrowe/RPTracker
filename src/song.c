#include <rp6502.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "song.h"
#include "constants.h"
#include "files.h"
#include "input.h"
#include "instruments.h"
#include "opl.h"
#include "player.h"
#include "screen.h"
#include "sequencer.h"
#include "undo.h"

uint8_t cur_order_idx = 0;
uint16_t song_length = 1;
bool is_song_mode = false;

char active_filename[64] = "UNTITLED.RPT";
char dialog_buffer[13];        // 8.3
static uint8_t dialog_pos = 0;
enum Dialog dialog;
bool settings_changed = false;
static enum { THEN_NOTHING, THEN_LOAD, THEN_QUIT } then; // Once it's saved, or needn't be
bool is_dialog_active = false;

// Small enough that the music goes on between one and the next
#define DISK_CHUNK 256

uint8_t read_order_xram(uint8_t index) {
    return xram0_peek8(ORDER_LIST_XRAM + index) & (MAX_PATTERNS - 1);
}

void write_order_xram(uint8_t index, uint8_t pattern_id) {
    xram0_poke8(ORDER_LIST_XRAM + index, pattern_id);
}

static bool save_xram(int fd, uint16_t addr, uint16_t count) {
    while (count) {
        int n = write_xram(addr, count < DISK_CHUNK ? count : DISK_CHUNK, fd);
        if (n <= 0) return false;
        addr += (uint16_t)n;
        count -= (uint16_t)n;
        seq_poll();
    }
    return true;
}

static bool save_ram(int fd, const void* from, uint16_t count) {
    const uint8_t* p = from;
    while (count) {
        int n = write(fd, p, count < DISK_CHUNK ? count : DISK_CHUNK);
        if (n <= 0) return false;
        p += n;
        count -= (uint16_t)n;
        seq_poll();
    }
    return true;
}

static bool load_xram(int fd, uint16_t addr, uint16_t count) {
    while (count) {
        int n = read_xram(addr, count < 0x4000 ? count : 0x4000, fd);
        if (n <= 0) return false;
        addr += (uint16_t)n;
        count -= (uint16_t)n;
    }
    return true;
}

static bool load_ram(int fd, void* to, uint16_t count) {
    uint8_t* p = to;
    while (count) {
        int n = read(fd, p, count < DISK_CHUNK ? count : DISK_CHUNK);
        if (n <= 0) return false;
        p += n;
        count -= (uint16_t)n;
    }
    return true;
}

const char* base_name(const char* path) {
    const char* name = path;
    for (; *path; path++) if (*path == '/' || *path == ':') name = path + 1;
    return name;
}

static void set_filename(const char* filename) {
    strncpy(active_filename, filename, sizeof(active_filename) - 1);
}

// "RPT4", then this, the instruments, the patterns, and the order list
typedef struct {
    char magic[4];
    uint8_t octave;
    uint8_t volume;
    uint16_t length;
    uint16_t bpm;       // From RPT3
} Header;
_Static_assert(sizeof(Header) == 10, "as in the files");

bool save_song(const char* filename) {
    uint16_t mark = undo_mark();
    bool settings = settings_changed;
    settings_changed = false;
    Header h = {{'R', 'P', 'T', '4'}, current_octave, current_volume, song_length, seq.bpm};
    // To another file first: the old one is whole until the new one is, whatever happens to the power.
    // The dialog can't type a $, so it's nobody's song
    char temp[sizeof(active_filename) + 4];
    strcpy(temp, filename);
    char* dot = strrchr(temp, '.');
    if (!dot || strpbrk(dot, "/:")) dot = temp + strlen(temp);
    strcpy(dot, ".$$$");

    int fd = open(temp, O_WRONLY | O_CREAT | O_TRUNC);
    bool ok = fd >= 0
        && save_ram(fd, &h, sizeof(h))
        && save_ram(fd, user_bank, sizeof(user_bank))
        && save_xram(fd, 0x0000, ORDER_LIST_XRAM + MAX_ORDERS);
    if (fd >= 0 && close(fd) < 0) ok = false;
    if (ok) {
        unlink(filename); // As rename() won't replace it. If that goes wrong now, the new one is still there
        ok = rename(temp, filename) == 0;
    } else if (fd >= 0) {
        unlink(temp);
    }
    if (ok) {
        set_filename(filename);
        undo_saved(mark);
    } else {
        settings_changed |= settings;
    }
    draw_status_message(ok ? "SAVED" : "SAVE FAILED");
    return ok;
}

void load_song(const char* filename) {
    int fd = open(filename, O_RDONLY);
    if (fd < 0) {
        draw_status_message("NOT FOUND");
        return;
    }

    Header h;
    uint8_t version = 0;
    uint16_t before = 8; // Bytes before the patterns
    bool ok = load_ram(fd, &h, 8) && memcmp(h.magic, "RPT", 3) == 0;
    if (ok) version = h.magic[3];
    // RPT1 is for tools/convert_rpt12.py
    ok = ok && version >= '2' && version <= '4' && h.length >= 1 && h.length <= MAX_ORDERS_USER;
    if (ok && version >= '3') {
        ok = load_ram(fd, &h.bpm, 2);
        before = 10;
    } else {
        h.bpm = 150;
    }

    // Some RPT2 files have only the first 32767 bytes of patterns: the order list is what ends the file
    long size = lseek(fd, 0, SEEK_END);
    lseek(fd, before, SEEK_SET);
    if (version == '4') before += sizeof(user_bank);
    size -= before + MAX_ORDERS;
    if (!ok || size <= 0 || size > ORDER_LIST_XRAM) {
        close(fd);
        draw_status_message("NOT A SONG");
        return;
    }

    seq_stop();
    undo_forget();
    if (version == '4') ok = load_ram(fd, user_bank, sizeof(user_bank));
    else memcpy(user_bank, gm_bank, sizeof(user_bank));
    OPL_ForgetPatches();
    xram0_set(0x0000, 0, ORDER_LIST_XRAM + MAX_ORDERS);
    ok = ok && load_xram(fd, 0x0000, (uint16_t)size) && load_xram(fd, ORDER_LIST_XRAM, MAX_ORDERS);
    close(fd);

    current_octave = h.octave > 8 ? 8 : h.octave;
    current_volume = h.volume > 63 ? 63 : h.volume;
    song_length = h.length;
    set_bpm(h.bpm > 240 ? 240 : (uint8_t)h.bpm);
    settings_changed = false;
    cur_pattern = read_order_xram(0);
    set_filename(filename);
    refresh_all_ui();
    draw_status_message(ok ? "LOADED" : "READ ERROR");
    seq_resync();
}

void open_dialog(enum Dialog which) {
    dialog = which;
    is_dialog_active = true;
    dialog_buffer[0] = '\0';
    // To save it again takes only Enter
    if (which == DIALOG_SAVE && strcmp(active_filename, "UNTITLED.RPT") != 0 && strlen(active_filename) < sizeof(dialog_buffer))
        strcpy(dialog_buffer, active_filename);
    dialog_pos = strlen(dialog_buffer);
    if (which == DIALOG_LOAD) files_open();
    update_dialog();
}

static void close_dialog(void) {
    is_dialog_active = false;
    refresh_all_ui();
}

static void go_on(void) {
    uint8_t next = then;
    then = THEN_NOTHING;
    if (next == THEN_LOAD) open_dialog(DIALOG_LOAD);
    if (next == THEN_QUIT) {
        player_panic();
        exit(0);
    }
}

static void ask(uint8_t next) {
    then = next;
    if (undo_is_saved() && !settings_changed) go_on();
    else open_dialog(DIALOG_UNSAVED);
}

void ask_load(void) {
    ask(THEN_LOAD);
}

void ask_quit(void) {
    ask(THEN_QUIT);
}

void dialog_keys(void) {
    if (key_pressed(KEY_ESC)) {
        close_dialog();
        then = THEN_NOTHING;
        if (dialog == DIALOG_LOAD) files_cancel();
        return;
    }

    if (dialog == DIALOG_UNSAVED) {
        if (key_pressed(KEY_S)) {
            open_dialog(DIALOG_SAVE);
        } else if (key_pressed(KEY_D)) {
            close_dialog();
            go_on();
        }
        return;
    }

    if (dialog == DIALOG_LOAD) {
        const char* name = files_keys();
        if (name) {
            close_dialog();
            load_song(name);
        }
        return;
    }

    if (key_pressed(KEY_ENTER) && dialog_pos) {
        close_dialog();
        if (save_song(dialog_buffer)) go_on();
        else then = THEN_NOTHING;
        return;
    }

    if (key_repeat(KEY_BACKSPACE) && dialog_pos > 0) {
        dialog_buffer[--dialog_pos] = '\0';
        update_dialog();
    }

    char c = typed_character();
    if (c && dialog_pos < sizeof(dialog_buffer) - 1) {
        dialog_buffer[dialog_pos++] = c;
        dialog_buffer[dialog_pos] = '\0';
        update_dialog();
    }
}
