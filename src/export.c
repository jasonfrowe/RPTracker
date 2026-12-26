#include <rp6502.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "export.h"
#include "constants.h"
#include "opl.h"
#include "player.h"
#include "screen.h"
#include "sequencer.h"
#include "song.h"

#define MAX_FRAMES 36000U // 10 minutes
#define FRAME 735U        // Samples at 44100 Hz
#define MAX_WAIT 89       // Frames that fit in 16 bits of samples

bool is_exporting = false;

static int fd;
static bool failed;
static uint16_t used;     // Bytes waiting in the buffer
static uint32_t written;  // Bytes in the file
static uint16_t delay;    // Frames since the last write

static struct {
    char magic[4];
    uint32_t eof_offset;     // Offsets are from where they stand
    uint32_t version;
    uint32_t sn76489_clock;
    uint32_t ym2413_clock;
    uint32_t gd3_offset;
    uint32_t samples;
    uint32_t loop_offset;
    uint32_t loop_samples;
    uint32_t rate;
    uint32_t unused1[3];
    uint32_t data_offset;
    uint32_t unused2[6];
    uint32_t ym3812_clock;
    uint32_t unused3[11];
} header;
_Static_assert(sizeof(header) == 0x80, "a VGM's header");

static void flush(void) {
    uint16_t done = 0;
    while (done < used && !failed) {
        int n = write_xram(EXPORT_BUF_XRAM + done, used - done, fd);
        if (n <= 0) failed = true;
        else done += (uint16_t)n;
    }
    written += used;
    used = 0;
}

static void put(uint8_t byte) {
    if (used == EXPORT_BUF_SIZE) flush();
    xram0_poke8(EXPORT_BUF_XRAM + used++, byte);
}

static void put_bytes(const void* from, uint8_t count) {
    const uint8_t* p = from;
    while (count--) put(*p++);
}

static void put_text(const char* s) {
    do {
        put(*s);
        put(0);
    } while (*s++);
}

static void put_wait(void) {
    while (delay) {
        uint8_t n = delay < MAX_WAIT ? delay : MAX_WAIT;
        delay -= n;
        if (n == 1) {
            put(0x62);
        } else {
            uint16_t samples = n * FRAME;
            put(0x61);
            put(samples & 0xFF);
            put(samples >> 8);
        }
    }
}

void export_write(uint8_t reg, uint8_t data) {
    put_wait();
    put(0x5A);
    put(reg);
    put(data);
}

static uint32_t position(void) {
    return written + used;
}

// Title and system, of eleven texts in UTF-16
static void put_tag(const char* title) {
    static const char system[] = "Picocomputer 6502", by[] = "RPTracker";
    struct { char magic[4]; uint32_t version, size; } tag = {
        {'G', 'd', '3', ' '}, 0x100, 2 * (strlen(title) + strlen(system) + strlen(by) + 11)
    };
    put_bytes(&tag, sizeof(tag));
    put_text(title);
    for (uint8_t i = 0; i < 3; i++) put_text("");
    put_text(system);
    for (uint8_t i = 0; i < 4; i++) put_text("");
    put_text(by);
    put_text("");
}

bool export_song(void) {
    char name[sizeof(active_filename) + 4];
    strcpy(name, active_filename);
    // An extension, and not a dot in a folder's name
    char* dot = strrchr(name, '.');
    if (!dot || strpbrk(dot, "/:")) dot = name + strlen(name);
    strcpy(dot, ".VGM");

    fd = open(name, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) return false;

    bool was_song_mode = is_song_mode;
    seq_stop();
    OPL_Init(); // The file starts from a chip like this

    failed = false;
    used = delay = 0;
    written = 0;
    memset(&header, 0, sizeof(header));
    put_bytes(&header, sizeof(header)); // It's filled in at the end
    is_exporting = true;
    export_write(0x01, 0x20);
    uint32_t loop = position();

    is_song_mode = true;
    seq_start(0);
    uint16_t frames = 0;
    while (frames < MAX_FRAMES && !failed && seq_tick(true)) {
        frames++;
        delay++;
    }
    put_wait();

    // The loop's start only has what differs from a chip that's been set up, so the end leaves it like that
    for (uint8_t ch = 0; ch < 9; ch++) OPL_NoteOff(ch);
    for (uint8_t reg = 0x02; reg <= 0xF5; reg++) OPL_Write(reg, 0);
    put(0x66);

    memcpy(header.magic, "Vgm ", 4);
    header.gd3_offset = position() - offsetof(typeof(header), gd3_offset);
    *dot = '\0';
    put_tag(base_name(name));
    flush();

    header.eof_offset = written - offsetof(typeof(header), eof_offset);
    header.version = 0x151;
    header.samples = header.loop_samples = (uint32_t)frames * FRAME;
    header.loop_offset = loop - offsetof(typeof(header), loop_offset);
    header.rate = 60;
    header.data_offset = sizeof(header) - offsetof(typeof(header), data_offset);
    header.ym3812_clock = 3579545;
    if (lseek(fd, 0, SEEK_SET) != 0 || write(fd, &header, sizeof(header)) != sizeof(header)) failed = true;
    if (close(fd) < 0) failed = true;

    is_exporting = false;
    is_song_mode = was_song_mode;
    seq_stop();
    OPL_Init(); // The chip has heard none of this
    seq_resync();
    return !failed;
}
