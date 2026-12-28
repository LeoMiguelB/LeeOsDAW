# Getting Started

This guide walks you through building LeeOsDAW and making your first beat, 808 slide line, and saved project in about 60 seconds.

---

## 1. Prerequisites

To build LeeOsDAW from source on Linux, you need:
- **CMake** 3.22 or newer
- **Clang** (`clang` and `clang++` with C++20 support)
- **Ninja** build tool
- **Git** (used automatically by CMake FetchContent to download JUCE 8, CLAP 1.2.2, and Catch2 into `.deps/`)
- Standard Linux audio/GUI development libraries required by JUCE (e.g., ALSA / JACK / PipeWire, X11, FreeType, fontconfig)

---

## 2. Build & Run

From the repository root:

```bash
# Configure using the default preset (Clang + Ninja + RelWithDebInfo)
cmake --preset default

# Build the desktop app, plugin scanner, and test suite
cmake --build build -j

# Launch LeeOsDAW
./build/leeos_daw_artefacts/RelWithDebInfo/LeeOsDAW
```

*(Optional)* Verify everything passes on your machine:

```bash
ctest --preset default
```

> **Tip — Audio Startup:** LeeOsDAW opens your default audio output at **48 kHz / 128 samples** and automatically connects available MIDI inputs. If no audio device is available (e.g., headless server), it opens cleanly in **Offline** mode—check the bottom-right corner of the Statusline.

---

## 3. Your First Beat & Melody in 60 Seconds

When LeeOsDAW opens, you start in **`NORMAL`** mode with 4 pre-wired channels:

| Channel | Name | Default Mixer Insert | Cut Self |
| :---: | :--- | :---: | :---: |
| `1` | **Kick** | `I1` | Off |
| `2` | **Snare** | `I2` | Off |
| `3` | **Hat** | `I3` | Off |
| `4` | **808** | `I4` | **On** |

The pattern is 16 steps long (one 4/4 bar of 16th notes) at **120.0 BPM**.

### Step 1: Load Your Drum Samples (`:load` or Browser)
Press `:` to open the Command Bar at the bottom of the screen, type the command, and hit `Enter`. Supported formats include **WAV, AIFF, FLAC, and Ogg Vorbis**.

```text
:load 1 /path/to/kick.wav
:load 2 /path/to/snare.wav
:load 3 /path/to/hihat.wav
:load 4 /path/to/808.wav
```

*(If a file path contains spaces, wrap it in quotes: `:load 1 "/home/you/My Samples/kick.wav"`. You can also press **`gb`** or run `:browser /path/to/samples` to open the docked Browser pane!)*

### Step 2: Program a 4-on-the-Floor Kick (Normal Mode)
Your cursor starts on Channel 1 (`Kick`), Step 1 (`CH 1 : ST 1`).
1. Press `Enter` to turn on Step 1.
2. Press `4l` (move right 4 steps) -> `Enter` (Step 5).
3. Press `4l` -> `Enter` (Step 9).
4. Press `4l` -> `Enter` (Step 13).

### Step 3: Rapid-Fire Hi-Hats (Insert Mode)
1. Press `2j` to move down to Channel 3 (`Hat`), then move to Step 1 (or click Step 1 on row 3).
2. Press `i` to enter **`INSERT`** mode.
3. In Insert mode, `Space` (or `Enter`) toggles the current step **and automatically moves right 1 step**:
   - Tap `Space`, `l`, `Space`, `l`, `Space`, `l`... to lay down eighth-note hats in seconds!
4. Press `Esc` to return to **`NORMAL`** mode.

### Step 4: Copy & Repeat with Visual Mode
Want to duplicate a 4-step rhythm across the whole bar?
1. Move to Step 1 on your Hat channel and press `v` to enter **`VISUAL`** mode.
2. Press `3l` to highlight Steps 1–4.
3. Press `y` to yank (copy) the selection (this returns you to `NORMAL` mode).
4. Move to Step 5 (`4l`) and type **`3p`** to paste 3 copies back-to-back across Steps 5–16!

### Step 5: Write an 808 Slide Line in the Piano Roll (`gp`)
1. Move down to Channel 4 (`808`) and press **`gp`** (or type `:pr`) to open and focus the **Piano Roll**.
2. Press `Enter` on tick 0 at `C4` to place a bass note, then press **`3>`** to stretch it out to a full beat (`4` 16th notes).
3. Move right 2 steps (`2l`), move up an octave (`12k`), press `Enter` to place a high note, and press **`S`** (`Shift+s`) to mark it as a **Slide** note!
4. Press **`Space`** to hear your 808 smoothly glide up an octave without retriggering.

> **Made a mistake?** Press **`u`** to undo at any time, or **`Ctrl-r`** to redo!

### Step 6: Load Plugins & Mix Levels
Want to add a synth or effects? Scan your system plugins once (safely out-of-process):
```text
:scan
:add Lead
:plugin 5 Surge
:fx ins1 Compressor
```
To open a plugin's native GUI window, highlight its channel or mixer strip and press **`go`**. Or press **`/`** to open the **Fuzzy Palette** and jump straight to any plugin, parameter, sample, or action!

To mix levels:
1. Press **`Ctrl-w l`** to jump focus to the **Mixer** pane (or click any mixer strip).
2. Use `h` and `l` to select strips (`M`, `1`..`16`).
3. Use `k` / `j` (or `=` / `-`) to nudge volume up/down in `0.5 dB` increments, or drag the fader with your mouse.
4. Use `[` and `]` to pan left and right.
5. Press `m` to mute or `s` to solo the selected strip.

### Step 7: Jam Live on Your Keyboard (`P`) or MIDI Controller
1. Focus any channel (sampler or CLAP/VST3/LV2 synth) and press **`P`** (`Shift+p`) to enter **`PLAY`** mode.
2. Play notes on your QWERTY keyboard (`z`–`,` for C4–C5, `q`–`i` for C5–C6) right over your looping beat!
3. Press **`Esc`** when finished to return to `NORMAL` mode.

> **Have a MIDI keyboard?** Just play it! Hardware MIDI is always live in every mode and triggers whichever channel your cursor is currently on.

### Step 8: Save Your Project & Quit Cleanly
Save your entire session (samples, Piano Roll notes, mixer routing, and plugin states) to a `.leeos` JSON file:
```text
:w my_first_beat.leeos
```
Next time you open LeeOsDAW, reload it with `:e my_first_beat.leeos`. When you're done, type `:q` (or `:quit`) and hit `Enter`.

---

## Mouse Parity Quick Reference

Prefer clicking? Everything you just did has a direct mouse action:

| Action | Mouse Control |
| :--- | :--- |
| Play / Stop | Click **PLAY / STOP** in Transport Bar |
| Change BPM | Click `-` / `+`, or click & drag **BPM** vertically |
| Toggle Step | Click any step cell in the Channel Rack |
| Mute / Solo / Cut Self | Click **M**, **S**, or **C** on a Channel row (or **M** / **S** on a Mixer strip) |
| Adjust Volume | Click & drag any Mixer fader vertically |
| Switch Pane Focus | Click anywhere inside the Channel Rack, Piano Roll, Browser, or Mixer pane |

---

**Next up:** [Modes & Keybindings](Modes-and-Keybindings.md) | [Piano Roll](Piano-Roll.md) | [Plugins & Workflow](Plugins-and-Workflow.md) | [Wiki Home](Home.md)
