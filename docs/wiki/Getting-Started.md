# Getting Started

This guide walks you through building LeeOsDAW and making your first beat, 808 slide line, Song arrangement, and WAV bounce in about 60 seconds.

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

> **Tip — Audio Startup:** LeeOsDAW opens your default audio output (and input when available) at **48 kHz / 128 samples** and automatically connects available MIDI inputs. If no audio device is available (e.g., headless server), it opens cleanly in **Offline** mode—check the bottom-right corner of the Statusline.

---

## 3. Your First Beat, Arrangement & WAV Bounce in 60 Seconds

When LeeOsDAW opens as a fresh desktop session, you start in **`NORMAL`** mode, **`Pattern`** transport mode, on **Pattern 1**, with an **empty Channel Rack (0 channels)**.

- Press **`:add <name>`** to create a new channel, press **`gf`** to pick a sample into a new channel, or **drag-and-drop** audio files (`.wav`, `.aiff`, `.flac`, `.ogg`) directly onto the Channel Rack or Playlist.
- Adding an Audio clip to the Playlist automatically creates a synced **`[AUDIO]`** row in the Channel Rack (1 row per unique audio source path) for unified mixer routing, gain, stereo pan, mute, and solo control.

> **Note:** Headless automated test sessions default to a 4-channel fixture (`Kick`, `Snare`, `Hat`, `808`) for deterministic regression testing.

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

### Step 6: Arrange a Song on the Playlist (`ga` & `Ctrl-t`)
Ready to turn your loop into a real track?
1. Create a second pattern for a variation or fill:
   ```text
   :pat 2 "Drum Fill"
   ```
   Program a quick snare fill on Pattern 2, then switch back with `:pat 1`.
2. Press **`ga`** (or run `:playlist`) to open and focus the **16-track Playlist**.
3. Place Pattern 1 across bars 1–3 by pressing `Enter`, `l`, `Enter`, `l`, `Enter`, or place clips directly via Ex commands:
   ```text
   :clip pat 1 1 1 3
   :clip pat 1 4 2 1
   ```
4. Want to drop in a vocal chop or drum loop and lock it to your tempo? Place an Audio clip and turn on real-time **STFT Stretch**:
   ```text
   :clip audio 2 1 /path/to/loop.wav ins5
   :stretch 3 on 1.0 0 128
   ```
5. Add a smooth volume fade-in on Insert 5 across Bars 1–2:
   ```text
   :auto 3 1 2 ins5 0.0 1.0
   ```
6. Press **`Ctrl-t`** (or run `:mode song`) to switch from **Pattern** mode to **Song** mode, then hit **`Space`** to play your full arrangement!

### Step 7: Load Plugins, Sends & Mix Levels
Want to add a synth, reverb send, or sidechain ducking? Scan your system plugins once (safely out-of-process):
```text
:scan
:add Lead
:plugin 5 Surge
:fx ins10 Reverb
:send ins2 ins10 -6.0 post
:sidechain ins1 ins4
```
To open a plugin's native GUI window, highlight its channel or mixer strip and press **`go`**. Or press **`/`** to open the **Fuzzy Palette** and jump straight to any plugin, parameter, sample, or action!

To mix levels:
1. Press **`Ctrl-w l`** to jump focus to the **Mixer** pane (or click any mixer strip).
2. Use `h` and `l` to select strips (`M`, `1`..`16`).
3. Use `k` / `j` (or `=` / `-`) to nudge volume up/down in `0.5 dB` increments, or drag the fader with your mouse.
4. Use `[` and `]` to pan left and right.
5. Press `m` to mute or `s` to solo the selected strip.

### Step 8: Jam Live, Record a Take & Bounce to WAV
- **Jam Live (`P` or MIDI):** Focus any channel and press **`P`** (`Shift+p`) to play notes on your QWERTY keyboard (`z`–`,` for C4–C5, `q`–`i` for C5–C6). Press **`Esc`** when done. Hardware MIDI keyboards work live in every mode!
- **Record Live Audio (`:arm` & `:rec`):** Arm an insert and record a take straight into your Playlist:
  ```text
  :arm ins6
  :rec vocal_take1.wav
  ```
  Run `:rec` again to stop—your recorded WAV is automatically added as an Audio clip on the Playlist.
- **Export Your Finished Track (`:export`):** Bounce your entire Song (or active Pattern) offline:
  ```text
  :export my_song_master.wav 32f
  :export my_song_cd.wav 16b
  ```
- **Save & Quit (`:w` / `:q` / `:q!` / `:wq`):** Save your entire session (all 64 patterns, Playlist clips, Stretch settings, sends/sidechain, and plugin states) to a DAW-managed project folder (`project.leeos` schema v3 plus `samples/`, `recordings/`, `exports/`, and `backups/`). External samples are copied into `samples/` with relative paths so the folder stays portable. The window title shows `*` when there are unsaved changes; `:q` (and window close / OS quit) opens an in-app confirmation modal (**Save & Quit**, **Discard & Quit**, **Cancel**) if dirty, `:q!` discards immediately, and `:wq` saves then quits:
  ```text
  :w my_first_song
  :q
  ```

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
| Switch Pane Focus | Click anywhere inside the Channel Rack, Piano Roll, Playlist, Browser, or Mixer pane |

---

**Next up:** [Modes & Keybindings](Modes-and-Keybindings.md) | [Playlist & Stretch](Playlist-and-Stretch.md) | [Recording & Export](Recording-and-Export.md) | [Wiki Home](Home.md)
