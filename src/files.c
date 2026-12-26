#include <rp6502.h>
#include <string.h>
#include <unistd.h>
#include "files.h"
#include "constants.h"
#include "input.h"
#include "screen.h"
#include "sequencer.h"
#include "song.h"

#define MAX_FILES 160
#define MAX_NAME  63   // active_filename has room for that

#define ATTR_HIDDEN 0x02
#define ATTR_FOLDER 0x10

// Names in XRAM, each after a letter that sorts folders first
#define FOLDER 'A'
#define SONG   'B'
static uint16_t names_end;
static uint16_t list[MAX_FILES];
static char entry[MAX_NAME + 2];

uint8_t files_count, files_at, files_top;
char files_path[128];
char files_typed[13];
static char came_from[sizeof(files_path)];

static char upper(char c) {
    return c >= 'a' && c <= 'z' ? c - 32 : c;
}

// The toolchain has no compare()
static int8_t compare(const char* a, const char* b, uint8_t n) {
    for (; n; n--, a++, b++) {
        uint8_t x = upper(*a), y = upper(*b);
        if (x != y) return x < y ? -1 : 1;
        if (!x) break;
    }
    return 0;
}

static const char* read_entry(uint8_t i) {
    xram0_read(entry, NAMES_XRAM + list[i], sizeof(entry));
    return entry;
}

const char* files_name(uint8_t i) {
    return read_entry(i) + 1;
}

bool files_is_folder(uint8_t i) {
    return read_entry(i)[0] == FOLDER;
}

static bool add(char type, const char* name) {
    static char added[MAX_NAME + 2];
    uint8_t size = strlen(name) + 2;
    if (files_count == MAX_FILES || names_end + sizeof(entry) > NAMES_SIZE) return false;
    added[0] = type;
    strcpy(added + 1, name);
    xram0_write(NAMES_XRAM + names_end, added, size);

    // Where it goes, by halves
    uint8_t low = 0, high = files_count;
    while (low < high) {
        uint8_t middle = (low + high) / 2;
        if (compare(read_entry(middle), added, 255) > 0) high = middle;
        else low = middle + 1;
    }
    for (uint8_t i = files_count++; i > low; i--) list[i] = list[i - 1];
    list[low] = names_end;
    names_end += size;
    return true;
}

static void move_to(uint8_t i) {
    files_at = i;
    if (files_at < files_top) files_top = files_at;
    if (files_at >= files_top + FILES_SHOWN) files_top = files_at - FILES_SHOWN + 1;
    update_dialog();
}

static void read_folder(void) {
    static f_stat_t info;
    files_count = files_top = 0;
    names_end = 0;
    files_typed[0] = '\0';
    if (!getcwd(files_path, sizeof(files_path))) files_path[0] = '\0';

    // Every folder but the top one, whose name ends in a slash or a drive's colon
    size_t length = strlen(files_path);
    if (length && files_path[length - 1] != '/' && files_path[length - 1] != ':') add(FOLDER, "..");

    int dir = f_opendir(".");
    bool full = false;
    while (dir >= 0 && !full && f_readdir(&info, dir) >= 0 && info.fname[0]) {
        seq_poll();
        size_t n = strlen(info.fname);
        if (info.fname[0] == '.' || (info.fattrib & ATTR_HIDDEN) || n > MAX_NAME) continue;
        if (info.fattrib & ATTR_FOLDER) full = !add(FOLDER, info.fname);
        else if (n > 4 && compare(info.fname + n - 4, ".RPT", 255) == 0) full = !add(SONG, info.fname);
    }
    if (dir >= 0) f_closedir(dir);
    if (full) draw_status_message("TOO MANY FILES");

    // On the song that's loaded, or else the first one
    uint8_t at = 0;
    while (at < files_count && files_is_folder(at)) at++;
    if (at == files_count) at = 0;
    for (uint8_t i = 0; i < files_count; i++)
        if (compare(files_name(i), active_filename, 255) == 0) at = i;
    move_to(at);
}

void files_open(void) {
    if (!getcwd(came_from, sizeof(came_from))) came_from[0] = '\0';
    read_folder();
}

void files_cancel(void) {
    if (came_from[0]) chdir(came_from);
}

static void enter(const char* folder) {
    char name[MAX_NAME + 1];
    strcpy(name, folder); // The list is about to go
    if (chdir(name) < 0) draw_status_message("CAN'T OPEN");
    else read_folder();
}

// The first name that starts with what's typed
static bool find(void) {
    uint8_t n = strlen(files_typed);
    for (uint8_t i = 0; i < files_count; i++) {
        if (compare(files_name(i), files_typed, n) == 0) {
            move_to(i);
            return true;
        }
    }
    return false;
}

const char* files_keys(void) {
    uint8_t n = strlen(files_typed);

    if (n ? key_repeat(KEY_BACKSPACE) : key_pressed(KEY_BACKSPACE)) {
        if (n) {
            files_typed[n - 1] = '\0';
            update_dialog();
        } else if (files_count && files_is_folder(0) && strcmp(files_name(0), "..") == 0) {
            enter("..");
        }
        return NULL;
    }
    if (!files_count) return NULL;

    int16_t to = files_at;
    if (key_repeat(KEY_UP)) to--;
    if (key_repeat(KEY_DOWN)) to++;
    if (key_repeat(KEY_PAGEUP)) to -= FILES_SHOWN;
    if (key_repeat(KEY_PAGEDOWN)) to += FILES_SHOWN;
    if (key_pressed(KEY_HOME)) to = 0;
    if (key_pressed(KEY_END)) to = files_count - 1;
    if (to < 0) to = 0;
    if (to >= files_count) to = files_count - 1;
    if (to != files_at) {
        files_typed[0] = '\0';
        move_to((uint8_t)to);
        return NULL;
    }

    char c = typed_character();
    if (c && n < sizeof(files_typed) - 1) {
        files_typed[n] = c;
        files_typed[n + 1] = '\0';
        if (!find()) files_typed[n] = '\0';
        return NULL;
    }

    if (key_pressed(KEY_ENTER)) {
        const char* name = files_name(files_at);
        if (!files_is_folder(files_at)) return name;
        enter(name);
    }
    return NULL;
}
