#include <rp6502.h>
#include <stdlib.h>
#include "block.h"
#include "constants.h"
#include "input.h"
#include "midi.h"
#include "opl.h"
#include "player.h"
#include "screen.h"
#include "sequencer.h"
#include "song.h"

// Opt-in to CRT command line arguments (ARGV) storage allocation
void *__argv_mem(size_t size)
{
    return malloc(size);
}

static void frame(void)
{
    handle_input();
    midi_task();
    seq_poll();

    if (is_dialog_active) {
        dialog_keys();
    } else {
        if (key_pressed(KEY_ESC)) {
            // Letting go of a selection shouldn't stop the music
            if (selecting) block_clear();
            else player_panic();
        }
        if (is_ctrl_down() && key_pressed(KEY_Q)) {
            player_panic();
            exit(0);
        }
        player_keys();
    }
    seq_poll();

    update_meters();
}

int main(int argc, char *argv[])
{
    xram0_set(0x0000, 0, TEXT_CONFIG); // Patterns and order list
    xregn(0, 0, 0, 1, KEYBOARD_INPUT);
    xregn(0, 1, 0x01, 1, OPL_ADDR);
    OPL_Init();
    init_graphics();
    player_init();

    if (argc > 1 && argv[1][0]) load_song(argv[1]);

    seq_resync();
    uint8_t last = RIA.vsync;
    while (1) {
        // The music first, whatever there is to draw; and always some of that
        seq_poll();
        uint8_t now = RIA.vsync;
        if (now != last) {
            last = now;
            frame();
        }
        screen_draw();
    }
}
