#include <rp6502.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include "export.h"
#include "constants.h"
#include "effects.h"
#include "opl.h"
#include "player.h"
#include "screen.h"
#include "sequencer.h"
#include "song.h"

#define MAX_FRAMES 36000U // 10 minutes

bool is_exporting = false;

static int fd;
static bool failed;
static uint16_t used;     // Bytes waiting in the buffer
static uint16_t written;  // To the file, modulo 64 KB
static uint16_t delay;    // Frames since the last write
static bool have_last;    // A write waits here until its delay is known
static uint8_t last_reg, last_data;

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

static void packet(uint8_t reg, uint8_t data, uint16_t wait) {
    if (used + 4 > EXPORT_BUF_SIZE) flush();
    RIA.addr0 = EXPORT_BUF_XRAM + used;
    RIA.step0 = 1;
    RIA.rw0 = reg;
    RIA.rw0 = data;
    RIA.rw0 = (uint8_t)wait;
    RIA.rw0 = (uint8_t)(wait >> 8);
    used += 4;
}

void export_write(uint8_t reg, uint8_t data) {
    if (have_last) packet(last_reg, last_data, delay);
    last_reg = reg;
    last_data = data;
    have_last = true;
    delay = 0;
}

bool export_song(void) {
    char name[sizeof(active_filename) + 4];
    strcpy(name, active_filename);
    // An extension, and not a dot in a folder's name
    char* dot = strrchr(name, '.');
    if (dot && !strpbrk(dot, "/:")) *dot = '\0';
    strcat(name, ".BIN");

    fd = open(name, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) return false;

    bool was_song_mode = is_song_mode;
    seq_stop();

    failed = have_last = false;
    used = written = delay = 0;
    is_exporting = true;
    OPL_Init();

    is_song_mode = true;
    seq_start(0);
    for (uint16_t frame = 0; frame < MAX_FRAMES && !failed && seq_tick(true); frame++) delay++;

    OPL_Clear(); // So that nothing hangs over into the loop
    packet(last_reg, last_data, 0);
    do packet(0xFF, 0xFF, 0); while ((written + used) & 511);
    flush();
    if (close(fd) < 0) failed = true;

    is_exporting = false;
    is_song_mode = was_song_mode;
    seq_stop();
    OPL_Init(); // The chip has heard none of this
    seq_resync();
    return !failed;
}
