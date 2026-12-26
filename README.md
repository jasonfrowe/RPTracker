# RPTracker (v0.95)
### A Native 6502 Music Tracker for the RP6502 (Picocomputer)

**RPTracker** is a music composition tool designed for the [RP6502 Picocomputer](https://github.com/picocomputer). It features a 640x480 VGA interface and plays through the RIA's built-in **OPL2**. It provides a classic "tracker" workflow with modern high-resolution visual feedback.

![Screen Shot](images/Tracker_screenshot.png)

---

## 🎹 Keyboard Control Reference

### 1. Musical Keyboard (Piano Layout)
RPTracker uses a standard "FastTracker II" style layout mapping:
*   **Lower Octave (C-3 to B-3):** `Z S X D C V G B H N J M`
*   **Upper Octave (C-4 to B-4):** `Q 2 W 3 E R 5 T 6 Y 7 U`

### 2. Global "Brush" Controls
These keys adjust the settings used when recording **new** notes.
*   **F1 / F2**: Decrease / Increase global keyboard **Octave**.
*   **F3 / F4**: Previous / Next **Instrument** (Wraps 00-FF).
*   **[ / ]**: Decrease / Increase global **Volume** (Range 00-3F).
*   **F5**: **Instrument Pick.** Samples the Instrument and Volume from the grid into your current Brush.

### 3. Transport & Navigation
*   **Arrow Keys**: Navigate the 9-channel pattern grid.
*   **ENTER**: **Play / Pause.** Starts playback from the current cursor position (or, with Follow Mode off, from where it stopped).
*   **SHIFT + ENTER**: **Stop & Reset.** Resets playback to the start of the pattern/song and silences all voices.
*   **F6**: **Toggle Follow Mode.** 
    *   *ON (Green):* Grid follows the playhead.
    *   *OFF (Red):* Grid stays put while music plays in the background. In Song Mode another pattern can be edited meanwhile; the slot that's playing is green in the sequence.
*   **F7 / SHIFT + F7**: **Increase / Decrease BPM.** Hold to repeat. Adjusts the song tempo (60-240 BPM, default 150). Display updates in real-time on the dashboard.
*   **ESC**: **Emergency Panic.** Immediate silence on all channels. With a selection, while typing effects or in the instrument editor, it only leaves that.

### 4. Editing & Grid Commands
*   **Spacebar**: Toggle **Record Mode** (ON/OFF).
    *   *OFF (Blue Cursor / Green HUD):* Navigation only. Live keys play sounds for preview.
    *   *ON (Red Cursor / Red HUD):* Recording active.
*   **Ctrl + R**: Toggle **Append / Overwrite** recording method.
    *   *APP (Cyan REC HUD):* Append / Overdub Mode. Keeps existing notes, recording new hits on top. Ideal for layering loops.
    *   *OVR (Magenta REC HUD):* Tape-style Overwrite Mode. Erases existing note data on the active channel(s) as the playhead advances, replacing it with your live play.
*   **Ctrl + Z**: **Undo**, and **Ctrl + Y** (or Ctrl + SHIFT + Z): **Redo.** Hold to repeat. They cover notes, effects, blocks, the sequence, the song's length, the BPM and instruments, also when a MIDI knob changes them. A held key is one step, and so is a chord, or what's recorded in one pass of a pattern. The last 1024 changes of a cell or setting are kept: three whole patterns, or hundreds of small edits. Loading a song forgets them.
*   **Backspace / Delete**: Clear the current cell (wipes Note, Ins, Vol, and Effect), or the selection.
*   **Grave ( ` )**: Insert **Note Off** (`===`) and **Kill Effect** (`F000`).
*   **- / =**: **Transpose** the note in the current cell by **1 semitone**.
*   **SHIFT + - / =**: **Transpose** the current cell by **12 semitones (1 Octave)**.
*   **ALT + - / =**: **Transpose Column.** Transposes the entire channel in the current pattern.
*   **SHIFT + F3 / F4**: Change the **Instrument** of the current cell only.
*   **SHIFT + [ / ]**: Adjust the **Volume** of the current cell only.
*   **\\**: **Type effects.** See [Effect Mode](#-effect-mode-toggle-with-).
*   **Ctrl + I** (or Insert): **Insert a row** at the cursor, in this channel or the selected ones: what's below moves down, and the last row is lost. **Ctrl + D**: **Delete the row**, and what's below moves up. With **SHIFT**, both do it in all nine channels.

### 5. Pattern & Sequence Management
*   **F9 / F10**: Jump to Previous / Next **Pattern ID** (The pattern currently on screen).
*   **F11 / F12**: Jump to Previous / Next **Sequence Slot** (Playlist position).
*   **SHIFT + F11 / F12**: Change the **Pattern ID** assigned to the current Sequence Slot.
*   **ALT + F11 / F12**: Decrease / Increase total **Song Length**.

### 6. Selections, Clipboard & Files
*   **SHIFT + Arrow Keys**: **Select** a block of rows and channels. The grid stops following the music while there's a selection. Moving without SHIFT, or ESC, clears it.
*   **Ctrl + A**: Select the whole channel; again, the whole pattern.
*   With a selection, transposing, SHIFT + F3 / F4, SHIFT + [ / ] and the effect keys change all of it, and leave its empty cells empty.
*   **Ctrl + C**: **Copy** the selection, or the whole pattern if there's none.
*   **Ctrl + X**: **Cut** the selection.
*   **Ctrl + V**: **Paste** at the cursor, over what's there. The cursor moves on past it, so that pressing it again repeats the block. Whole channels go to the top row, and whole rows to channel 0. What doesn't fit is left out.
*   **Ctrl + SHIFT + V**: **Mix.** Pastes only into cells with no note or effect.
*   **Ctrl + S**: **Save Song.** Opens a dialog to save the song to USB as an `.RPT` (v4) file. The music plays on. The song is written to a `.$$$` file first, which then takes the old one's place, so losing the power can't cost you both. If there's ever only a `.$$$` left, it's the whole new song: rename it to `.RPT`.
*   **Ctrl + O**: **Load Song.** Lists the `.RPT` files and folders on the USB drive. Arrows, Page Up / Down, Home and End move; typing jumps to a name; ENTER loads a song or opens a folder; Backspace goes up a folder; ESC cancels. Up to 160 are listed. Songs are saved in the folder that was last loaded from. (v2 to v4; `tools/convert_rpt12.py` converts v1).
*   **Ctrl + Q**: **Quit.**
*   Quitting or loading with **unsaved changes** asks first: S saves and then goes on, D discards them, ESC goes back.
*   **Ctrl + E**: **Export** the whole song beside it as a looping `.VGM` (YM3812), which VGM players and games can play. Up to 10 minutes.

### 7. VGM Files on a PC or Mac
`tools/rpt2vgm.py` does the same on the computer you build with, for one song or many. It runs the tracker in the emulator, so build that first:

```
tools/rpt2vgm.py music/DEMO.RPT          # music/DEMO.vgm, which loops
tools/rpt2vgm.py *.RPT -o vgm            # several, into a folder
tools/rpt2vgm.py SONG.RPT --once --title "My Song" --author "Me"
```

`--once` leaves out the loop, and lets the last notes ring.


## 🎚 Instrument Editor (Tab)

**Tab** goes to the operators' panels and back. Every instrument belongs to the song and is saved with it. Changes are heard at once: hold a key, or let the song play.

*   **Arrow Keys**: Choose a setting. **- / =** or **[ / ]**: Change it; with SHIFT, by 4.
*   **F3 / F4**: Previous / next instrument. The piano keys play it, and record nothing here.
*   **Ctrl + C / V**: Copy the whole instrument, and paste it over another.
*   **Backspace / Delete**: Back to the original of the built-in bank.
*   **Ctrl + Z / Y** undo and redo here too. **ESC** or **Tab** leaves.

Each operator has these. The **modulator** shapes the tone, and the **carrier** is what's heard:

| Setting | Range | |
| --- | --- | --- |
| **ATTACK**, **DECAY**, **RELEASE** | `0` - `F` | Speeds: `F` is the fastest. An attack of `0` is silent |
| **SUSTAIN** | `0` - `F` | How far the decay falls: `0` stays loud, `F` goes to silence |
| **HOLD** | ON / OFF | ON stays at the sustain level while the key is down; OFF goes on fading |
| **MULT** | `0` - `F` | Its frequency, as a multiple of the note's (`0` is a half) |
| **WAVE** | SINE, HALF, ABS, QRTR | Sine, its upper half, both halves upwards, and quarters |
| **LEVEL** | `00` - `3F` | The modulator's: more is brighter. The carrier's is the note's volume |
| **KEYLEV** | OFF, 1.5, 3.0, 6.0 | Higher notes are softer, by this many dB an octave |
| **KEYRATE** | ON / OFF | Higher notes have quicker envelopes |
| **TREMOLO**, **VIBRATO** | ON / OFF | The chip's own, at a fixed speed |

**FEEDBK** (`0` - `7`) feeds the modulator back into itself, towards noise. **TYPE** is FM, or ADD to hear both operators side by side.

---

## 🎛 MIDI Support

RPTracker features USB MIDI keyboard input integration (e.g. Arturia MiniLab 3). Connect your keyboard to the Picocomputer via USB to play and record.

### 1. MIDI Playback Modes
* **Channel-Mapped Mode (Default):** MIDI Channels 1–9 (`chan` 0–8) play directly on their corresponding tracker channels 0–8. This allows multitembral OPL playback and recording. Higher MIDI channels fallback to the active grid column.
* **Polyphonic Mode:** Spread notes across multiple tracker channels dynamically.
  * Toggle with **Ctrl + P**. Visual status is shown on the dashboard (`MIDI POLY: ON/OFF`).
  * **Cyclical Round-Robin Allocation:** Spreads new notes across channels sequentially. This prevents newly pressed notes from immediately killing the release tail (envelope decay) of previously released notes.
  * **Note-Matching Retrigger:** If a note is struck again before its release tail ends, it is retriggered on the same OPL voice to prevent duplicate voices from consuming all channels.
  * **Chord Recording:** In record (`edit`) mode, you can play a chord, and notes are entered on the same row across different columns. The playhead row only advances to the next step when you release all keys of the chord (MIDI held note count drops to 0).

### 2. Control Change (CC) Knob & Pad Assignments
The knobs and transport pads on your MIDI keyboard map to the following tracker parameters (values updated instantly on the UI):

| Control | MIDI CC / Msg | Action / Parameter Mapping | Range |
| --- | --- | --- | --- |
| **Encoder 1** | CC 74 | **Instrument Select** | `00` - `FF` (256 patches) |
| **Encoder 2** | CC 71 | **Volume Limiter (Peak cap)** | `00` - `3F` (0 - 63) |
| **Encoder 3** | CC 76 | **Tempo / BPM Adjust** | `60` - `240` BPM |
| **Encoder 4** | CC 77 | **Feedback / Synth Type** | `00` - `0F` (OPL `$C0` reg) |
| **Encoder 5** | CC 93 | **OP1 (Modulator) Mult/Vib** | `00` - `FF` (OPL `$20` reg) |
| **Encoder 6** | CC 18 | **OP1 (Modulator) KSL/LEV** | `00` - `FF` (OPL `$40` reg) |
| **Encoder 7** | CC 19 | **OP1 (Modulator) ATT/DEC** | `00` - `FF` (OPL `$60` reg) |
| **Encoder 8** | CC 16 | **OP1 (Modulator) SUS/REL** | `00` - `FF` (OPL `$80` reg) |
| **Fader 1**   | CC 82 | **OP2 (Carrier) MULT/VIB** | `00` - `FF` (OPL `$20` reg) |
| **Fader 2**   | CC 83 | **OP2 (Carrier) KSL/LEV** | `00` - `FF` (OPL `$40` reg) |
| **Fader 3**   | CC 85 | **OP2 (Carrier) ATT/DEC** | `00` - `FF` (OPL `$60` reg) |
| **Fader 4**   | CC 17 | **OP2 (Carrier) SUS/REL** | `00` - `FF` (OPL `$80` reg) |
| **Pitch Bend**| Pitch Bend Msg | **Real-Time Pitch Bend** | ±2 Semitones |
| **Mod Wheel** | CC 1 | **Vibrato Depth Control** | `00` - `0F` depth scale |
| **Prev Pattern Pad**| CC 56 | **Previous Pattern** | Value > 0 triggers |
| **Next Pattern Pad**| CC 57 | **Next Pattern** | Value > 0 triggers |
| **Poly Toggle Pad**| CC 58 | **Toggle Polyphonic Mode** | Value > 0 toggles |
| **Song/Pattern Pad**| CC 59 | **Toggle Song vs Pattern Mode**| Value > 0 toggles |
| **Record Pad** | CC 60 | **Toggle Record Mode** | Value > 0 toggles ON/OFF |
| **Panic Pad**  | CC 61 | **Panic (Kill All Notes)** | Value > 0 triggers panic |
| **Stop Pad**   | CC 62 | **Stop / Reset Playback** | Value > 0 stops & silences OPL |
| **Play Pad**   | CC 63 | **Start / Pause Playback** | Value > 0 triggers |

### 🥁 MIDI Pad Drum Kit (Channel 10)
When playing on MIDI Channel 10 (typically Bank B of your pads), notes **G#1 through D#2** (MIDI notes 32–39) are automatically remapped to trigger a polyphonic OPL2 drum kit. The notes are played at standard fundamental pitch **C3 (48)** and recorded directly into the sequencer with their respective percussion instruments:

* **Pad 1 (G#1 / 32)**: Bass Drum (`253`)
* **Pad 2 (A-1 / 33)**: Snare (`254`)
* **Pad 3 (A#1 / 34)**: Closed Hi-Hat (`255`)
* **Pad 4 (B-1 / 35)**: Open Hi-Hat (`180`)
* **Pad 5 (C-2 / 36)**: Hand Clap (`119`)
* **Pad 6 (C#2 / 37)**: Cowbell (`173`)
* **Pad 7 (D-2 / 38)**: Low Tom (`179`)
* **Pad 8 (D#2 / 39)**: Crash Cymbal (`183`)

---

## ⏱ Timing

A row is always **6 ticks**, and every effect counts in ticks, so effects stay locked to the rows at any tempo. At 150 BPM a tick is one 60 Hz frame. At other tempos rows and ticks fall on the nearest frame after they're due, and the difference is never lost: a song keeps its tempo for as long as it plays.

---

## 🛠 Effect Mode (Toggle with '/')

When in Effect Mode, the Instrument and Volume columns are replaced by a **4-digit Hex Effect** (`CSDT`). Each digit is edited independently to prevent value carry-over.

*   **SHIFT + [ / ]** : Change **Command** (Digit 1 - `X000`)
*   **[ / ]**       : Change **Style**   (Digit 2 - `0X00`)
*   **SHIFT + ' / ;**: Change **Param Hi** (Digit 3 - `00X0`)
*   **' / ;**       : Change **Param Lo** (Digit 4 - `000X`)

**To type them, press \\**: the next digit is highlighted, and `0`-`9` and `A`-`F` go in. After four it moves on to the next row. Left and right go through the digits and channels; Backspace or Delete clears the effect and leaves the note. The piano is off meanwhile, and the grid doesn't follow the music. **\\** or ESC ends it.

### 🎹 Effect Command 1: Advanced Arpeggio (1SDT)
The Arpeggio engine retriggers the note on every cycle step to ensure a crisp, high-speed attack.

**Format: `1 S D T`**

*   **1**: Command ID (Arpeggio).
*   **S (Style)**: The movement pattern (16 styles available):
    
    **Basic 2-Note Patterns:**
    *   `0`: **UP** - Root, +Depth (classic oscillation)
    *   `1`: **DOWN** - +Depth, Root (inverted oscillation)
    
    **Major/Minor Triads (4-Note with Octave):**
    *   `2`: **MAJOR** - Root, +4, +7, +12 - *Ignores D*
    *   `3`: **MINOR** - Root, +3, +7, +12 - *Ignores D*
    *   `6`: **SUS4** - Root, +5, +7, +12 - *Ignores D*
    *   `7`: **SUS2** - Root, +2, +7, +12 - *Ignores D*
    *   `9`: **AUG**  - Root, +4, +8, +12 - *Ignores D*
    
    **7th & Specialized Chords (4-Note):**
    *   `4`: **MAJ7**  - Root, +4, +7, +11 - *Ignores D*
    *   `5`: **MIN7**  - Root, +3, +7, +10 - *Ignores D*
    *   `8`: **DIM**   - Root, +3, +6, +9  - *Ignores D*
    *   `A`: **POWER** - Root, +7, +12, +12 - *Ignores D*

    **Guitar Strums (6-Note Open-Voiced Cycles):**
    *   `C`: **GTR MAJOR** - Emulates open G-Major (0, 4, 7, 12, 16, 19)
    *   `D`: **GTR MINOR** - Emulates open G-Minor (0, 3, 7, 12, 15, 19)
    *   `E`: **GTR MAJ9**  - Lush open Major 9th (0, 0, 4, 7, 11, 14)

    **Special Effects:**
    *   `B`: **UPDOWN** - Root, +Depth, +Depth, Root (bounce pattern)
    *   `F`: **DOUBLE** - Root, Root, +Depth, +Depth (stutter effect)

*   **D (Depth)**: The interval in semitones (0-F). Used by styles 0, 1, B, F. Ignored by preset chord patterns.
*   **T (Timing)**: The cycle speed (mapped to a Musical LUT):
    *   `0-2`: High-speed "Buzz" (1-3 ticks)
    *   `3`: **1 Row** (6 ticks) - Standard rhythmic speed
    *   `7`: **2 Rows** (12 ticks)
    *   `B`: **4 Rows** (24 ticks - 1 Beat)
    *   `F`: **16 Rows** (96 ticks - 1 Bar)

**Usage Examples:**
- `1203`: Standard Major chord arpeggio, 1 row per note.
- `1C01`: Fast Guitar Major strum (creates a "shimmering" chord effect).
- `1E02`: Open-voiced Major 9th "jazz" strum at medium-high speed.
- `10C3`: Simple octave oscillation (Up 12 semitones, every 1 row).
- `F000` or `0000`: Stop all effects on the channel.

---

### 🎶 Effect Command 2: Portamento (2SDT)
Portamento creates pitch slides. In RPTracker, this effect steps through full semitones at a designated speed.

**Format: `2 S D T`**

*   **S (Mode)**:
    *   `0`: **Up (Infinite)** - Slides upward until the note ends or hits MIDI max.
    *   `1`: **Down (Infinite)** - Slides downward until the note ends or hits MIDI min.
    *   `2`: **Up (Relative)** - Slides upward by **T** semitones (0=Octave).
    *   `3`: **Down (Relative)** - Slides downward by **T** semitones (0=Octave).
*   **D (Speed)**: Ticks between each 1-semitone step (1=Fastest).
*   **T (Value)**:
    *   Modes 0/1: Ignored.
    *   Modes 2/3: Number of semitones to slide.

**Usage Examples:**
- `2212`: Slide up 2 semitones very quickly (1 tick per step).
- `2347`: Slide down a perfect 5th (7 semitones) at a medium pace.
- `2010`: Fast "Laser" rising sound effect.
- `F000` or `0000`: Stop portamento effect.

**Notes:**
- Portamento and Arpeggio are mutually exclusive - activating one disables the other.
- The effect automatically stops when reaching the target note.
- Combine with Note Off (`===`) for creative pitch drops.

---

### 🎚️ Effect Command 3: Volume Slide (3SDT)
Volume Slide uses 8.8 fixed-point math to create perfectly smooth fades.

**Format: `3 S D T`**

*   **3**: Command ID (Volume Slide).
*   **S (Mode)**: The slide direction:
    *   `0`: **UP** - Increases volume toward maximum or target
    *   `1`: **DOWN** - Decreases volume toward silence or target
    *   `2`: **TO TARGET** - Slides to the specific volume in T
    
*   **D (Speed)**: How fast (1-F). From full to silence takes 32 rows divided by D, at any tempo:
    *   `1`: Very slow fade (32 rows)
    *   `2-4`: Slow fade (smooth, musical)
    *   `5-8`: Medium fade (noticeable change)
    *   `9-C`: Fast fade (dramatic effect)
    *   `D-F`: Very fast fade (instant change)

*   **T (Target)**: The target volume or limit (0-F, scaled to 0-63):
    *   **Mode 0**: Target volume for fade-in (0 = fade to max volume 63)
    *   **Mode 1**: Target volume for fade-out (0 = fade to silence)
    *   **Mode 2**: Exact target volume (0=silent, F=max)

**Usage:**
- `3020`: Fade up to max volume at speed 2 (smooth crescendo).
- `3130`: Fade down to silence at speed 3 (smooth fade-out).
- `3048`: Fade up to medium volume (8/15 = ~34/63) at speed 4.
- `3218`: Fade to medium volume (8/15) at speed 1 (slow swell).
- `30FF`: Fast fade to max.
- `F000` or `0000`: Stop volume slide effect.

**Notes:**
- It starts from the row's volume if there's a note, and otherwise from the volume that's sounding.
- Volume slide works independently with arpeggio and portamento effects.
- The effect automatically stops when reaching the target volume.
- Perfect for dynamic expression, drum envelopes, and atmospheric pads.

---

### 🎸 Effect Command 4: Synced Vibrato (4RDT)
Vibrato adds expressive pitch oscillation to sustained notes. The effect is locked to the song tempo using a high-precision LFO that nudges the OPL2 F-Number without retriggering the note, ensuring a smooth "singing" quality.

**Format: `4 R D T`**

*   **4**: Command ID (Vibrato).
*   **R (Rate)**: Oscillation speed (1-F):
    *   `1-4`: Slow, graceful vibrato (ideal for strings and pads).
    *   `5-9`: Medium, musical vibrato (standard lead default).
    *   `A-F`: Fast, frantic vibrato (intense or specialized effects).
    *   *Note: Rate scales automatically with BPM to stay in sync with the beat.*
    
*   **D (Depth)**: Intensity of the pitch swing (1-F):
    *   `1-3`: Subtle shimmer (adds warmth).
    *   `4-8`: Musical swing (±1 semitone range).
    *   `9-F`: Heavy siren (dramatic pitch variation).

*   **T (Waveform)**: The oscillation shape:
    *   `0`: **SINE** - Natural, smooth modulation.
    *   `1`: **TRIANGLE** - Linear "wah-wah" feel.
    *   `2`: **SQUARE** - Alternating trill between two pitches.

**Usage:**
- `4420`: Classic musical vibrato - moderate rate, subtle depth, sine wave.
- `4130`: Slow, deep pitch swell for atmospheric pads.
- `4A80`: High-speed, heavy vibrato for aggressive FM leads.
- `4822`: Rhythmic square-wave trill.
- `F000` or `0000`: Stop vibrato effect.

**Notes:**
- **Smooth Transition:** Only the pitch changes, which prevents "clicking" or "beeping" during oscillation.
- **Mutually Exclusive:** Activating Vibrato disables any running Arpeggio or Portamento on that channel.
- **Persistence:** Vibrato continues across empty rows (`0000`) until the note ends or is stopped via `F000`.

---

### ✂️ Effect Command 5: Note Cut (5__T)
Note Cut silences a note after a specified number of ticks, creating staccato rhythms and percussive effects.
Perfect for drum programming, rhythmic patterns, and tight, punchy sequences.

**Format: `5 _ _ T`**

*   **5**: Command ID (Note Cut).
*   **T (Cut Time)**: Ticks before silencing (1-F):
    *   `1`: Cut after 1 tick (very short note)
    *   `2-3`: Cut after 2-3 ticks (staccato)
    *   `4-6`: Cut after 4-6 ticks (normal, 1 row = 6 ticks)
    *   `7-9`: Cut after 7-9 ticks (short sustain)
    *   `A-F`: Cut after 10-15 ticks (longer sustain)
    *   `0` defaults to 1 tick

**Usage:**
- `5003`: Cut note after 3 ticks (half a row) - tight hi-hat pattern.
- `5006`: Cut note after full row - standard staccato.
- `500C`: Cut after 2 rows (12 ticks) - medium sustain.
- `5001`: Extremely short note - percussive effect.

**Notes:**
- The cut stops the channel's other effects too, so nothing strikes the note again.
- Perfect for drum patterns and rhythmic sequences.
- Combine with retrigger for stuttering effects.

---

### ⏱️ Effect Command 6: Automatic Feedback Echo (6VDT)
This effect creates a rhythmic, decaying series of echoes on the same channel. Unlike a standard delay, this engine triggers the original note immediately on the beat and then schedules "bounces" that fade away over time.

**Format: `6 V D T`**

*   **V (Volume)**: The starting volume of the *first* echo (0-F). 
    *   Each subsequent bounce automatically decays (by 8 of 63, about 6 dB) until the volume hits zero.
*   **D (Delay)**: The number of ticks between each bounce (1-F). 
    *   Lower values create a "buzz" or "slapback"; higher values create rhythmic "galloping" echoes.
*   **T (Transpose)**: Pitch offset for the echoes in semitones (0-F). 
    *   All bounces will be shifted by this amount relative to the original note.

**Usage Examples:**
- `6F40`: **Classic Echo.** The note repeats at full volume after 4 ticks and then slowly fades away while looping.
- `6C27`: **Harmonic Strum.** A Perfect 5th (+7 semitones) repeats every 2 ticks, sounding like a fast, cascading chord.
- `691C`: **Octave Thickener.** Adds a fast, quieter octave-up double (+12 semitones) every 1 tick for a "shimmer" effect.
- `6F10`: **Slapback.** A single fast, loud repeat that adds weight to percussion or leads.

**Notes:**
- **Persistence:** The echo continues to bounce across empty rows (`0000`) until the volume reaches zero.
- **Auto-Kill:** Entering a new note on the channel or using `F000` will immediately kill any active echo feedback.
- **Monophonic Nature:** Since the OPL2 is monophonic per channel, each echo bounce will cut off the tail of the previous bounce.

---

### 💡 Pro-Tip for Composers
Because the echoes retrigger the instrument, this effect works best with **Pluck** or **Percussive** patches (Piano, Glockenspiel, Guitar). If used with a long "Sustain" patch (like a Flute or Pad), the echo will sound like a rhythmic "re-bowing" of the note.

---

### 🔁 Effect Command 7: Retrigger (7__T)
Retrigger repeatedly restarts a note at regular intervals, creating stuttering, rolls, and rapid-fire effects.
Essential for drum rolls, glitchy effects, and rhythmic intensity.

**Format: `7 _ _ T`**

*   **7**: Command ID (Retrigger).
*   **T (Speed)**: Ticks between retriggers (0-F):
    *   `0`: Defaults to 3 ticks (2 retriggers per row)
    *   `1`: Every tick (6 retriggers per row) - machine gun
    *   `2`: Every 2 ticks (3 retriggers per row) - fast roll
    *   `3`: Every 3 ticks (2 retriggers per row) - standard roll
    *   `4-6`: Every 4-6 ticks (slower rolls)
    *   `7-C`: Every 7-12 ticks (rhythmic patterns)
    *   `D-F`: Very slow retriggers

**Usage:**
- `7003`: Standard snare roll (retrigger every 3 ticks).
- `7001`: Ultra-fast buzz effect (every tick).
- `7006`: Retrigger every row (rhythmic stutter).
- `700C`: Retrigger every 2 rows (slow repeat).

**Notes:**
- Retriggers start immediately and continue until stopped.
- Perfect for drum rolls, glitch effects, and rhythmic tension.
- Combine with volume slide for dynamic rolls.
- Works with all other effects.

---

### 📢 Effect Command 8: Synced Tremolo (8RDT)
Tremolo adds volume oscillation to sustained notes, creating rhythmic pulsing and "gating" effects. Like vibrato, it is perfectly synced to the BPM, making it a powerful tool for electronic and techno textures.

**Format: `8 R D T`**

*   **8**: Command ID (Tremolo).
*   **R (Rate)**: Pulsing speed (1-F):
    *   `1-4`: Slow swells and rhythmic breathing.
    *   `5-9`: Standard rhythmic pulsing.
    *   `A-F`: Fast "helicopter" or "flutter" effects.
    *   *Note: Rate scales automatically with BPM to stay in sync with the beat.*
    
*   **D (Depth)**: Intensity of the volume change (1-F):
    *   `1-4`: Subtle pulsing (adds movement to pads).
    *   `5-9`: Distinct rhythmic volume shifts.
    *   `A-F`: Full "On/Off" gating (dramatic dynamic effect).

*   **T (Waveform)**: The oscillation shape:
    *   `0`: **SINE** - Smooth, rounded volume pulses.
    *   `1`: **TRIANGLE** - Constant rising and falling volume.
    *   `2`: **SQUARE** - Sharp rhythmic "chopping" (Trance gate effect).

**Usage:**
- `8440`: Classic tremolo - moderate rate and depth, sine wave.
- `88F2`: Fast, total square-wave gate (Techno/Hardstyle pulsing).
- `8130`: Very slow, subtle volume "breathing" for background chords.
- `8681`: Rhythmic triangle-wave pulse.
- `F000` or `0000`: Stop tremolo effect.

**Notes:**
- **Independent Logic:** Tremolo can run simultaneously with Vibrato, Arpeggio, or Portamento.
- **Safety:** Automatically clamps to OPL2 volume limits (0-63) to prevent audio glitches.
- **Visuals:** The dashboard channel meters (`METERS`) will bounce in real-time with the tremolo effect.

---

### 🎛️ Effect Command 9: Fine Pitch (9_XX)
Fine Pitch applies subtle pitch adjustments for microtuning, chorus effects, and detuning.
This command uses an **8-bit signed value** to represent the detune amount in **1/32 semitone** steps.

**Format: `9 X X` (Hex)**

*   **9**: Command ID (Fine Pitch).
*   **XX (Detune Amount)**: Signed 8-bit value (-128 to +127).
    *   **Rate**: Each step is **1/32 of a semitone** (approx 3 cents).
    *   **Positive Values (01 to 7F)**: Pitch Up.
        *   `01` = +1/32 semitone (very subtle).
        *   `08` = +1/4 semitone.
        *   `10` = +1/2 semitone.
        *   `20` = +1 semitone.
    *   **Negative Values (FF down to 80)**: Pitch Down.
        *   `FF` (-1)  = -1/32 semitone.
        *   `F0` (-16) = -1/2 semitone.
        *   `E0` (-32) = -1 semitone.
        *   `80` (-128) = -4 semitones (Max downward detune).

**Usage:**
- `9002`: Very slight upward detune (Chorus effect).
- `90FE`: Very slight downward detune (-2/32).
- `9010`: Up 1/2 semitone.
- `90F0`: Down 1/2 semitone.
- `9080`: Hard drop (Down 4 semitones).

**Notes:**
- Fine pitch is applied once on note trigger (not continuous).
- Perfect for chorus/ensemble effects using multiple channels.
- OPL2 has limited fine-tuning precision - effect is approximate.
- Combine detuned channels for thick, wide sounds.
- Works with all other effects.

---

### 🎲 Effect Command A: Stochastic Generator (ASDT)
Creates infinite, scale-locked random melodies. The engine picks a random note from a specific musical scale every T ticks.

**Format: `A S D T`**

*   **S (Scale)**: DNA of the melody:
    *   `0`: Chromatic (Chaos)
    *   `1`: Major
    *   `2`: Minor
    *   `3`: Major Pentatonic (Safe/Happy)
    *   `4`: Minor Pentatonic (Blues/Rock)
    *   `5`: Whole Tone (Dreamy)
    *   `6`: Diminished
    *   `7`: 5ths & Octaves
*   **D (Depth)**: Range of the "wander" (1-F steps up the scale).
*   **T (Timing)**: How often to pick a new note (mapped to Musical LUT).

**Usage:**
- `A372`: Fast "computer glitch" sounds in Major Pentatonic (Range: 7 notes).
- `A4F7`: Slow, bluesy random background notes (Range: 3 octaves, Speed: 2 rows).

---

## 🎚️ Combining Effects

Effects in RPTracker can run simultaneously or sequentially, but some combinations have specific behaviors and limitations.

### ✅ Compatible Combinations (Run Simultaneously)

These effects work together and can create complex, layered sounds:

**Arpeggio + Volume Control:**
```
Row 00: C-3 00 3F 12C3  ← Major arpeggio starts
Row 04: ... .. .. 3130  ← Volume slide down (arpeggio keeps running)
Row 08: ... .. .. 0000  ← Empty row (both effects continue)
```

**Arpeggio + Tremolo:**
```
Row 00: C-3 00 3F 12C3  ← Major arpeggio
Row 01: ... .. .. 8440  ← Add tremolo (pitch + volume oscillation)
```

**Portamento + Volume Slide:**
```
Row 00: C-3 00 3F 2244  ← Slide up 4 semitones
Row 02: ... .. .. 3020  ← Fade in while sliding
```

**Vibrato + Tremolo:**
```
Row 00: C-3 00 3F 4420  ← Vibrato on note
Row 01: ... .. .. 8440  ← Add tremolo (rich modulation)
```

**Any Effect + Note Cut:**
```
Row 00: C-3 00 3F 12C3  ← Major arpeggio
Row 04: ... .. .. 5006  ← Cut after 6 ticks (stops arp cleanly)
```

### ❌ Mutually Exclusive Effects

These effects cannot run simultaneously - activating one disables the other:

**Arpeggio ⟷ Vibrato:**
```
Row 00: C-3 00 3F 12C3  ← Arpeggio starts
Row 04: ... .. .. 4420  ← Vibrato replaces arpeggio
```
- Both modulate pitch but use different techniques.
- Code explicitly disables arpeggio when starting vibrato and vice versa.

**Arpeggio ⟷ Portamento:**
```
Row 00: C-3 00 3F 12C3  ← Arpeggio starts
Row 04: ... .. .. 2244  ← Portamento replaces arpeggio
```
- Portamento kills arpeggio when activated.

### ⚠️ Effects That Retrigger Notes

These effects restart the note, interrupting any running pitch-based effects:

**Fine Pitch (9XXX)** - Immediately retriggers on parse
**Echo (6XXX)** - Strikes again with every bounce
**Retrigger (7XXX)** - Explicitly designed to retrigger repeatedly

**Example - Fine Pitch Interrupts Arpeggio:**
```
Row 00: C-3 00 3F 12C3  ← Major arpeggio starts
Row 04: ... .. .. 9002  ← Fine pitch retriggers note, stops arpeggio!
```

**Better Approach - Stop First:**
```
Row 00: C-3 00 3F 12C3  ← Major arpeggio
Row 04: ... .. .. F000  ← Stop all effects
Row 05: C-3 00 3F 9002  ← New note with fine pitch
```

### 🎵 Effect Persistence Rules

1. **Effects persist across empty rows** until explicitly changed or stopped.
2. **Use `F000` to stop all effects** on a channel.
3. **Use `0000` on empty rows** to indicate "no change" (effects continue).
4. **New note without effect** (`0000`) stops all effects.
5. **New note with an effect** starts that effect again from the note, even if the row before had the same one. An echo, cut, slide or portamento from before ends; an arpeggio, generator, vibrato, tremolo or retrigger goes on with the new note.

**Example - Long-Running Effect:**
```
Row 00: C-3 00 3F 4420  ← Vibrato starts
Row 01: ... .. .. 0000  ← Empty (vibrato continues)
Row 02: ... .. .. 0000  ← Empty (vibrato continues)
Row 03: ... .. .. 0000  ← Empty (vibrato continues)
Row 04: ... .. .. F000  ← Stop vibrato
```

### 💡 Advanced Combinations

**Layered Modulation (Multiple Channels):**
```
Chan 0: C-3 00 3F 12C3  ← Major arpeggio
Chan 1: E-3 00 3F 9002  ← Detuned major third (chorus)
Chan 2: G-3 00 3F 900E  ← Detuned fifth (wide chord)
```

**Dynamic Arpeggio:**
```
Row 00: C-3 00 3F 12C3  ← Major arpeggio at full volume
Row 08: ... .. .. 3130  ← Fade out while arpeggating
Row 10: ... .. .. 5006  ← Cut cleanly
```

**Rhythmic Texture:**
```
Row 00: C-3 00 3F 7003  ← Retrigger every 3 ticks
Row 04: ... .. .. 8240  ← Add tremolo for pulsing rolls
```

**Delayed Harmony:**
```
Row 00: C-3 00 3F 0000  ← Base note
Row 00: ... .. .. 6743  ← Delay +7 semitones, 4 ticks (harmony echo)
```

---

## 🎼 Instrument Bank
RPTracker includes a 256-instrument GM-compatible OPL2 patch bank loaded from **gm_bank[]** in [instruments.c](src/instruments.c).
Each instrument is an **OPL_Patch** struct containing 11 registers that define the FM synthesis parameters.

### Using Instruments
*   **F3/F4**: Cycle through instruments (auto-exits effect view mode).
*   **F5**: Pick instrument from cell under cursor.
*   **SHIFT + F3/F4**: Change instrument of current cell only.
*   **Instrument Range**: 0x00-0xFF (256 patches).

### Key Instruments (Patches 0-15)
*   **00-03**: Piano variations (Acoustic, Bright, Electric)
*   **04**: Honky-tonk Piano
*   **05-07**: Electric Piano variations (Rhodes, Chorus, Harpsichord)
*   **08-11**: Chromatic Percussion (Celesta, Glockenspiel, Music Box, Vibraphone)
*   **12-15**: Organ variations (Drawbar, Percussive, Rock, Church)

### Notable Categories
*   **16-23**: Guitars (Acoustic, Electric, Distortion, Harmonics)
*   **24-31**: Bass (Acoustic, Finger, Pick, Fretless, Slap, Synth)
*   **32-39**: Strings (Violin, Viola, Cello, Tremolo, Pizzicato, Harp)
*   **40-47**: Ensemble (Strings, Brass, Synth)
*   **48-55**: Brass (Trumpet, Trombone, Tuba, Horn, Saxophone)
*   **56-63**: Reed (Clarinet, Oboe, Bassoon)
*   **64-71**: Pipe (Flute, Pan Flute, Ocarina, Whistle)
*   **72-79**: Synth Lead (Square, Saw, Calliope, Chiff, Charang, Voice, Fifths, Bass)
*   **80-87**: Synth Pad (New Age, Warm, Polysynth, Choir, Bowed, Metallic, Halo, Sweep)
*   **88-95**: Synth Effects (Rain, Soundtrack, Crystal, Atmosphere, Brightness, Goblins, Echoes, Sci-Fi)
*   **96-103**: Ethnic (Sitar, Banjo, Shamisen, Koto, Kalimba, Bagpipe, Fiddle, Shanai)
*   **104-111**: Percussion (Tinkle Bell, Agogo, Steel Drums, Woodblock, Taiko, Tom, Synth Drum, Reverse Cymbal)
*   **112-119**: Sound Effects (Fret Noise, Breath, Seashore, Birds, Telephone, Helicopter, Applause, Gunshot)

### Instrument Sustain Characteristics
For sustained effects (vibrato, tremolo, arpeggios), choose instruments with:
*   **Low Release Rate**: Bottom nibble of `susrel` register (0=slowest, F=fastest).
*   **Sustained Volume**: Low sustain level (top nibble of `susrel`, 0=loudest).

**Good Sustain Examples:**
*   Instrument 9, 10: Bell sounds with long decay
*   Instrument 3: Bright Piano (moderate sustain)
*   Most Pad instruments (80-87): Designed for sustained notes

**Poor Sustain Examples:**
*   Instrument 0: Acoustic Piano (medium release = quick decay)
*   Percussion instruments: Designed for short hits

### Customizing Instruments
Edit [instruments.c](src/instruments.c) to customize patches. Each **OPL_Patch** contains:
```c
typedef struct {
    uint8_t m_ave, m_ksl, m_atdec, m_susrel, m_wave;  // Modulator
    uint8_t c_ave, c_ksl, c_atdec, c_susrel, c_wave;  // Carrier
    uint8_t feedback;
} OPL_Patch;
```

Rebuild after changes. Songs keep a copy of all 256 patches from when they were first saved, with whatever the MIDI knobs changed.

---

## 🖥 User Interface Guide

### The Dashboard (Top)
The top 27 rows provide a real-time view of the synthesizer and sequencer state:
*   **Status Bar:** Displays current Mode, Octave, Instrument name, Volume, and Sequencer status.
*   **Sequence Row:** A horizontal view of your song structure (e.g., `00 00 01 02`). The active slot is highlighted in **Yellow**.
*   **Operator Panels:** Shows the 11 raw OPL2 registers for the currently selected instrument (Modulator and Carrier).
*   **Channel Meters:** Visual bars that react to note volume and decay over time.
*   **Top Line:** The file, the CPU speed, and messages such as `SAVED` or `NOT FOUND`.

### The Grid (Bottom)
The pattern grid starts at **Row 28**.
*   **Dark Grey Bars:** Highlights every 4th row (0, 4, 8, etc.) to indicate the musical beat.
*   **Syntax Highlighting:**
    *   **White:** Musical Notes.
    *   **Muted Purple:** Instrument IDs.
    *   **Sage Green:** Volume Levels.
    *   **Cyan:** Dividers and Row Numbers.

## 🔨 Building

With [llvm-mos](https://llvm-mos.org/) and CMake 3.28 or later:

```
cmake --preset llvm-mos/Release
cmake --build --preset llvm-mos/Release
python3 tests/run.py
```

The ROM is `build/llvm-mos/release/RPTracker/RPTracker.rp6502`, with an emulator beside it. To open a song with it: `rp6502-emu RPTracker.rp6502 -- DEMO.RPT`.

---
*Created by Jason Rowe. Developed for the RP6502 Picocomputer Project.*
