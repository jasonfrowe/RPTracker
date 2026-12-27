# Handoff: 2026-12-26

## State
- v0.96, merged from `tune-up` into `main` (pull requests 3 and 4). SDK 0.46. Builds with the installed llvm-mos and with 23.5.0, the newest.
- `tests/run.py`: 65, all passing in the emulator, here and in GitHub's CI.
- **The GitHub release v0.96 is a draft**, with its notes and the ROM built from `main`. Publishing it makes the tag. Until then the latest is v0.9. If the ROM changes, replace it
  there and its target commit.
- README.md is the manual, CLAUDE.md how it's put together.

## This tune-up
The user asked for the newest SDK, no more FPGA, and good timing: it went off at every change of page, and the effects had trouble too.

- **Pages**: the first row of each took 8 frames for 6, as the sequencer waited for the grid to be drawn, and the time was lost. Now nothing waits. See CLAUDE.md.
- **Effects**, all found by comparing the code with the README:
  - The same effect on notes in a row worked only for the first: cut, echo, retrigger, vibrato, slide, portamento and fine pitch.
  - Echo, vibrato and tremolo stood still for a frame in every row at some tempos; arpeggios lost the part of a frame at each step; portamento and volume slides
    ignored the tempo.
  - A slide on an empty row began at silence. Tremolo there too.
  - Triangle vibrato jumped, "sine" was a triangle, and vibrato could bring a note back after its end. Its depth depended on the note.
  - A cut didn't stop an arpeggio. The generator took its random numbers from the frame counter, which goes in step with the notes.
  - Arpeggio, echo, retrigger and generator ignored a song's own instruments.
- **Files**: `DEMO` and `CHOPPER` loaded without their order lists, so pattern 0 played over and over. Saving says if it failed, and the music goes on meanwhile.
- **Export**: a song of one pattern was empty, a file that couldn't be made hung the tracker, and the chip was left out of step after.
- **MIDI**: a knob changed the instrument on all nine channels; now only where that instrument plays. Bend is 2 semitones, as the README says.
- **Ctrl+E now writes a VGM** instead of the old `.BIN`, which the user no longer needs. `tools/rpt2vgm.py` does it for many songs at once.
- **Follow off** lets another pattern be edited while the song plays. Alt+-/= transposes a column: it was in the README, but not in the code.
- Moving the cursor no longer loads the brush's instrument into the channel it comes to: it changed what was playing there.
- The FPGA build, the gamepad code (nothing used it) and the console messages are gone.

## Editing and files
- **Undo and redo** (`undo.c`), **selections**, cut, copy, paste and mix (`block.c`), and a **file list** with folders for Ctrl+O (`files.c`). README.md has the keys.
- **A warning** before quitting or loading over unsaved changes (`ask()` in `song.c`). The undo log knows whether it's back at what was saved. The octave and volume are
  in the file too, but don't count.
- **The instrument editor** (Tab, `patch.c`), in undo like all the rest, as are the BPM and MIDI's knobs. **Typing effects** (`\`), **inserting and deleting rows** (Ctrl+I, Ctrl+D).
- `malloc()` for the command line took a heap of 4 KB that wasn't there, and overwrote the program once less was free. It's gone.
- **Saving** goes to `NAME.$$$`, and then takes the old song's place. `rename()` doesn't replace a file, so there's a moment with only the `.$$$`, which is whole.
- Exporting with Record on and Overwrite set used to erase the pattern on the screen.

## The screen
- The user chose layout "A" of three drafts: boxes for the sequence, song, instrument and levels, and the keys by what they're for. Quiet lines and labels (`HUD_COL_LINE` and on, in
  `constants.h`), so that values stand out. The lines are code page 437's.

## To check by listening
- **Old songs sound different where they relied on the bugs**: `CHOPPER` has 48 detuned notes, most of which weren't.
- **Echo's first bounce** is at the volume that's given, as the README says. It was 8 lower.
- **Vibrato's depth**, now a semitone at 8 for every note; it was up to 1.5 for low ones.
- **Pause** now silences the notes: they used to hang.

## To check on hardware
- The instrument editor, typing effects, inserting and deleting rows, and undoing a MIDI knob. The user tried what came before, up to the safer saving ("works great"), and
  after these said "good to go", but not what they had tried.
- The file list on a USB stick: how long a big folder takes to read, and going up from the top folder.
- That it's as steady as in the emulator, with a USB keyboard and a MIDI one. MIDI was only tested by reading its bytes from a file.
- Saving to a slow USB stick while playing: a wait of over half a second is skipped, a shorter one is caught up with.

## Ideas, not started
- Below a frame: rows fall on 60 Hz frames, so at tempos that 900 doesn't divide by they're up to 16 ms uneven, though never adrift. The VIA's timer could do better, but
  the export, and what plays it, count frames.
- Naming instruments: the RPT format has no place for names. A web player like the games have.

## Notes
- `CMakeUserPresets.json` (the user's, not in Git) still has presets for the FPGA and for the older llvm-mos in `../llvm-mos`. They won't do: use `llvm-mos/Release`.
- CI used to import a Pac-Man NSF that isn't in the repository. It builds and runs the tests now, on pull requests and `main`. The Linux emulator needs
  libraries that GitHub's machine lacks, so `ci.yml` installs them.
- `music/` still has RPT2s. Loading and saving one makes it an RPT4.
