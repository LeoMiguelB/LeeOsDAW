# Ex Commands Reference

Press **`:`** in `NORMAL` mode to open the Command Bar in the statusline, type any command below, and press **`Enter`**.

---

## Conventions & Numbering

- **Case-insensitive:** `:BPM`, `:bpm`, `:Route`, and `:route` all work the same.
- **1-based numbering:** Everything you type uses human-friendly 1-based numbers:
  - **Channels:** `1` through `32` (matches the row number in the Channel Rack).
  - **Mixer Inserts:** `ins1` through `ins16` (or `1..16` when used as a channel routing destination).
  - **Master Bus:** `master` (or `0` when used as a channel routing destination).
- **Quotes for spaces:** Wrap file paths or channel names containing spaces in `"double quotes"` or `'single quotes'`.

---

## Quick Summary Table

| Command | Syntax | Valid Ranges / Values |
| :--- | :--- | :--- |
| **Tempo** | `:bpm <value>` | `20.0` .. `999.0` (decimals allowed) |
| **Pattern Length** | `:steps <count>` | Integer `1` .. `64` |
| **Add Channel** | `:add [name]` | Up to `32` total channels |
| **Load Sample** | `:load <ch> <path>` | `ch`: `1..32`; WAV, AIFF, FLAC, OGG |
| **Route Channel** | `:route <ch> <dest>` | `ch`: `1..32`; `dest`: `master`, `0`, `1..16`, `ins1..ins16` |
| **Route Mixer Insert** | `:route <insU> <dest>` | `insU`: `ins1..ins16`; `dest`: `ins1..ins16` or `master` |
| **Set Volume** | `:vol <target> <dB>` | `target`: `<ch>`, `ins1..ins16`, `master`; `dB`: `-60.0` .. `+6.0` |
| **Set Pan** | `:pan <target> <pan>` | `target`: `<ch>`, `ins1..ins16`, `master`; `pan`: `-1.0` .. `+1.0` |
| **Cut Self** | `:cutself <ch> [mode]` | `ch`: `1..32`; `mode`: `on`, `off`, or `toggle` (default) |
| **Quit** | `:q` or `:quit` | No arguments |

---

## Detailed Command Reference

### `:bpm` — Set Project Tempo
```text
:bpm <20..999>
```
Changes the transport tempo in beats per minute (supports decimals).

**Examples:**
```text
:bpm 128
:bpm 92.5
:bpm 140
```

---

### `:steps` — Set Pattern Length
```text
:steps <1..64>
```
Sets how many 16th-note steps are in the pattern loop (default is `16`, i.e., 1 bar of 4/4).

**Examples:**
```text
:steps 16    # 1 bar (default)
:steps 32    # 2 bars
:steps 64    # 4 bars (maximum)
:steps 12    # 3/4 or triplet-feel loop
```

---

### `:add` — Add a New Channel
```text
:add [name]
```
Appends a new channel to the Channel Rack (up to 32 channels). If you omit the name, it is automatically named `Ch N` (e.g., `Ch 5`). New channels auto-route to mixer insert `N` (capped at `ins16`).

**Examples:**
```text
:add
:add Clap
:add Open Hat
:add "Lead Synth"
```

---

### `:load` — Load an Audio Sample into a Channel
```text
:load <ch> <path>
```
Decodes and loads an audio file asynchronously in the background (without glitching live playback) and swaps it into channel `<ch>` (`1..32`). Supports JUCE basic formats: **WAV, AIFF, FLAC, and Ogg Vorbis**.

**Examples:**
```text
:load 1 /home/user/samples/kick.wav
:load 2 "./drums/snare_tight.flac"
:load 4 "/home/user/My 808s/spinz 808.wav"
```

---

### `:route` — Route Channels or Build Mixer Submixes
`:route` has two forms depending on whether the first argument is a **channel number** or a **mixer insert (`insN`)**:

#### 1. Route a Channel to a Mixer Insert (or Master)
```text
:route <ch> <1..16 | ins1..ins16 | master | 0>
```
Sends channel `<ch>` (`1..32`) to the chosen mixer insert or straight to Master.

**Examples:**
```text
:route 1 1          # Send Channel 1 (Kick) to Insert 1
:route 2 ins2       # Send Channel 2 (Snare) to Insert 2
:route 3 master     # Send Channel 3 (Hat) straight to Master
:route 4 0          # Same as master (0 = Master)
```

#### 2. Route a Mixer Insert to Another Insert (Submix Bus) or Master
```text
:route <ins1..ins16> <ins1..ins16 | master>
```
Re-routes an insert's output into another insert (for example, grouping Kick + Snare + Hat into a Drum Bus on `ins5`) or back to `master`.

> **Safety Check:** LeeOsDAW validates the mixer graph before applying changes. Feedback loops like `:route ins1 ins1` or `ins1 -> ins2 -> ins1` are rejected with an error in the statusline, keeping your current audio routing safe.

**Examples:**
```text
:route ins1 ins5     # Kick insert -> Drum Bus (Insert 5)
:route ins2 ins5     # Snare insert -> Drum Bus (Insert 5)
:route ins3 ins5     # Hat insert -> Drum Bus (Insert 5)
:route ins5 master   # Drum Bus -> Master
```

---

### `:vol` — Set Volume (Gain in dB)
```text
:vol <ch | ins1..ins16 | master> <-60.0..6.0>
```
Sets the exact fader level in decibels (`-60.0 dB` to `+6.0 dB`, where `0.0` is unity gain).

**Examples:**
```text
:vol 1 0             # Channel 1 at 0.0 dB (unity)
:vol 3 -6.5          # Channel 3 (Hat) turned down by 6.5 dB
:vol ins5 -3         # Mixer Insert 5 (Drum Bus) at -3.0 dB
:vol master -1.5     # Master bus at -1.5 dB
```

---

### `:pan` — Set Stereo Pan
```text
:pan <ch | ins1..ins16 | master> <-1.0..1.0>
```
Sets constant-power stereo panning, where `-1.0` is hard left, `0.0` is dead center, and `+1.0` is hard right.

**Examples:**
```text
:pan 3 0.25          # Channel 3 slightly right
:pan 2 -0.15         # Channel 2 slightly left
:pan ins4 0          # Center Mixer Insert 4
:pan master 0        # Center Master bus
```

---

### `:cutself` — Control Channel Cut Self
```text
:cutself <ch> [on | off | toggle]
```
Turns **Cut Self** on, off, or toggles it for channel `<ch>` (`1..32`). If you omit the second argument, it defaults to `toggle`.

**Examples:**
```text
:cutself 4 on        # Ensure 808 cuts itself on retrigger
:cutself 3 toggle    # Toggle Cut Self on Hat
:cutself 3           # Same as toggle
:cutself 1 off       # Allow Kick tails to overlap
```

---

### `:q` / `:quit` — Exit LeeOsDAW
```text
:q
:quit
```
Cleanly stops audio/MIDI devices and closes LeeOsDAW.

---

**Navigation:** [Wiki Home](Home.md) | [Getting Started](Getting-Started.md) | [Modes & Keybindings](Modes-and-Keybindings.md) | [Mixer & Signal Flow](Mixer-and-Signal-Flow.md)
