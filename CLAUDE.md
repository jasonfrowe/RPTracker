# RPTracker: a music tracker for the Picocomputer 6502's OPL2 (llvm-mos, C)

HANDOFF.md has the current state: keep it up to date. README.md is the manual, and **the spec of the effects**: change one, change the other.

## Build / test
- `cmake --preset llvm-mos/Release`, then `cmake --build --preset llvm-mos/Release -j8` → `build/llvm-mos/release/RPTracker/`
  (`.rp6502`, `.elf`, `.sym`, `rp6502-emu`). llvm-mos is in `~/.rp6502/llvm-mos/bin`. New sources go in CMakeLists.txt.
- Update the SDK with `cmake -P tools/rp6502.cmake`.
- `python3 tests/run.py [names] [--out DIR]`: about ten seconds. All must pass before a commit. A test builds a song, plays it, and looks at the voices
  and the OPL2's registers every frame. A fixed bug or a new effect gets one there. **The offsets at its top are into `Voice` and `SequencerState`**:
  change a struct, change them.
- A song in the emulator: `rp6502-emu RPTracker.rp6502 -- DEMO.RPT`, from the song's folder.
- Commit and push only when the user says so.
- Hardware and OS docs: https://picocomputer.github.io/

## Timing: the point of all this
- **One clock** (`sequencer.c`): each frame adds the BPM, a tick is 150 of those and a row 900. It's whole numbers, so nothing drifts. An effect's timer adds the
  BPM too and *subtracts* its period, never resets to 0. It starts at `row_start()`, as a row may be a part of a frame old when it's struck.
- **`seq_poll()` plays the frames that have passed**, and whatever takes long must call it on the way: disk, MIDI, drawing. The longest wait is 1.2 ms.
  It uses both XRAM portals: set `RIA.addr0` and `step0` again after it, or read into RAM first.
- **The sequencer never draws.** `screen.c` is told what's dirty, or sees it in `sync()`, and `screen_draw()` draws one piece per turn of the main loop: a row, a panel.
  Every piece goes through `at()`, which polls. Drawing the grid from the sequencer is what used to make every page's first row 8 frames, not 6.
- A row's nine notes are prepared one by one (up to 2.6 ms), then keyed on together (`OPL_HoldKeys`): 0.1 ms from first to last.
- Costs, of 133,000 cycles a frame: 7,000 on average for a full song, 40,000 at worst.
- No `printf`: 4 KB, and the console can block.

## How it fits together
- `main.c` the loop. `sequencer.c` the clock, rows and pages. `effects.c` voices and effects. `opl.c` the chip, with a shadow of its registers.
  `player.c` keys, editing, MIDI's meaning; `midi.c` its bytes. `song.c` files and the dialog. `export.c` Ctrl+E. `screen.c` the picture.
  `undo.c` every edit. `block.c` the selection and clipboard. `files.c` the load dialog's list. `patch.c` the instrument editor.
- `seq.row/order/pattern` is what plays; `cur_row/cur_order_idx/cur_pattern` is what's on the screen. They're the same only when following.
- `fx_row()` takes a cell, `arm()` starts a command, `fx_tick()` runs all of a channel's. A command starts again if there's a note with it or it isn't what
  the last row had. `Voice.note` is what effects start from, `sound` what's heard, `vol` 8.8: tremolo and vibrato are added on the way out, never stored.
- Notes always play from `user_bank`, the song's own copy. After changing it call `OPL_ForgetPatches()`, or a channel keeps the old one.
- A key or MIDI note that's held owns its channel (`player_is_live`): rows leave it alone.
- **Every edit goes through `undo.c`**: `undo_begin()`, then one of the `edit_...()`, never `write_cell()`, `set_bpm()` or `patch_set()`. A long one sets `edit_busy` and polls.
  The warning about unsaved changes asks the undo log too.
- Pitches are a note and 1/32 semitones. Volumes are 0-63.

## Memory
- XRAM: patterns at 0 (32 × 1440), order list $B400, file names or the export's buffer $B500, text $C000, clipboard $F850, OPL2 $FE00 (must start a page), keyboard $FFA0.
- About 2.5 KB of RAM is free, of which the stack uses under 200 bytes; the undo log has 7 KB. **No `malloc()`**: it takes 4 KB without looking, wraps round and
  overwrites the program. The test `memory` watches what's left. `-Oz`, but `-O2` for what plays and draws. CMake's own `-O3` is 46 KB too big.

## Files
- RPT4: `Header` in `song.c`, 256 patches × 11, patterns, order list (256). RPT3 has no patches, RPT2 no BPM. **`DEMO` and `CHOPPER` are RPT2s with only 32767
  bytes of patterns** (an old limit), so the loader works back from the file's end.
- Ctrl+E writes a VGM (`export.c`), and only that. The other projects' `mkopl.py` takes 127 writes a frame, so only what changes is written, and the end puts the
  chip back as it was at the loop's start. `tools/rpt2vgm.py` runs that export in the emulator, for many songs, and adds titles. Tests: `export`, `vgm`.

## Style
- Comments say why, briefly. Follow the code around them.
