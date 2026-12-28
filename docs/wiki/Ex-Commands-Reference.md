# Ex Commands Reference

Press **`:`** in `NORMAL` mode to open the Command Bar in the statusline, type any command below, and press **`Enter`**.

---

## Conventions & Numbering

- **Case-insensitive:** `:BPM`, `:bpm`, `:Route`, and `:route` all work the same.
- **1-based numbering:** Everything you type uses human-friendly 1-based numbers:
  - **Channels:** `1` through `32` (matches the row number in the Channel Rack).
  - **Mixer Inserts:** `ins1` through `ins16` (or `1..16` when used as a channel routing destination).
  - **Master Bus:** `master` (or `0` when used as a channel routing destination).
  - **FX Slots:** `1` through `8` on any mixer insert or Master (`0` refers to a channel's instrument plugin in `:param`).
- **Quotes for spaces:** Wrap file paths, plugin queries, or channel names containing spaces in `"double quotes"` or `'single quotes'`.

---

## Quick Summary Table

### Transport, Pattern & Channels
| Command | Syntax | Valid Ranges / Values |
| :--- | :--- | :--- |
| **Tempo** | `:bpm <value>` | `20.0` .. `999.0` (decimals allowed) |
| **Pattern Length** | `:steps <count>` | Integer `1` .. `64` (16th-note steps) |
| **Add Channel** | `:add [name]` | Up to `32` total channels |
| **Load Sample** | `:load <ch> <path>` | `ch`: `1..32`; WAV, AIFF, FLAC, OGG |
| **Cut Self** | `:cutself <ch> [mode]` | `ch`: `1..32`; `mode`: `on`, `off`, or `toggle` (default) |

### Mixer & Routing
| Command | Syntax | Valid Ranges / Values |
| :--- | :--- | :--- |
| **Route Channel** | `:route <ch> <dest>` | `ch`: `1..32`; `dest`: `master`, `0`, `1..16`, `ins1..ins16` |
| **Route Mixer Insert** | `:route <insU> <dest>` | `insU`: `ins1..ins16`; `dest`: `ins1..ins16` or `master` |
| **Set Volume** | `:vol <target> <dB>` | `target`: `<ch>`, `ins1..ins16`, `master`; `dB`: `-60.0` .. `+6.0` |
| **Set Pan** | `:pan <target> <pan>` | `target`: `<ch>`, `ins1..ins16`, `master`; `pan`: `-1.0` .. `+1.0` |

### Plugins & FX Chains
| Command | Syntax | Valid Ranges / Values |
| :--- | :--- | :--- |
| **Scan Plugins** | `:scan [dir]` | Optional directory (default: standard Linux CLAP/VST3/LV2 paths) |
| **Load Instrument** | `:plugin <ch> <query>` | `ch`: `1..32`; `query`: plugin name or substring |
| **Append Mixer FX** | `:fx <strip> <query>` | `strip`: `ins1..ins16` or `master`; up to 8 FX slots |
| **Toggle FX Bypass** | `:bypass <strip> <slot>` | `strip`: `ins1..ins16` or `master`; `slot`: `1..8` |
| **Remove FX** | `:rmfx <strip> <slot>` | `strip`: `ins1..ins16` or `master`; `slot`: `1..8` |
| **Set Plugin Param** | `:param <target> <slot> <param> <val>` | `slot`: `0` (instrument) or `1..8` (FX); `val`: `0.0` .. `1.0` |

### Panes, Project Files & App
| Command | Syntax | Valid Ranges / Values |
| :--- | :--- | :--- |
| **Toggle Piano Roll** | `:pr` | No arguments (same as `gp`) |
| **Toggle Browser** | `:browser [dir]` | Optional sample directory path (same as `gb`) |
| **Save Project** | `:w [path]` or `:save [path]` | `.leeos` JSON file (reuses current project path if omitted) |
| **Open Project** | `:e <path>` or `:open <path>` | Path to a `.leeos` JSON project file |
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
Sets how many 16th-note steps are in the pattern loop (default is `16`, i.e., 1 bar of 4/4 = `3840` ticks at 960 PPQN).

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

### `:scan` — Scan for CLAP, VST3 & LV2 Plugins
```text
:scan [dir]
```
Runs the standalone **`leeos_plugin_scanner`** subprocess to safely discover plugins without risking a DAW crash.
- Omit `[dir]` to scan standard Linux plugin paths (`/usr/lib/clap`, `~/.clap`, `/usr/lib/vst3`, `~/.vst3`, `/usr/lib/lv2`, `~/.lv2`).
- Provide `[dir]` to scan a custom plugin folder.
- Results are cached in `~/.config/LeeOsDAW/plugin_cache.json`, and any crashing or hung binary is automatically quarantined in `plugin_blacklist.json`.

**Examples:**
```text
:scan
:scan /opt/my-plugins/clap
```

---

### `:plugin` — Load an Instrument Plugin onto a Channel
```text
:plugin <ch> <query>
```
Finds the best-matching instrument plugin in the scanned catalog for `<query>` and loads it onto channel `<ch>` (`1..32`).

**Examples:**
```text
:plugin 5 Surge
:plugin 5 "Vital"
```

---

### `:fx` — Append an Effect Plugin to a Mixer Strip
```text
:fx <ins1..ins16 | master> <query>
```
Finds the best-matching effect plugin in the catalog for `<query>` and appends it to the mixer strip's FX chain (up to **8 FX slots** per strip). Mixer PDC automatically recomputes if the plugin reports latency.

**Examples:**
```text
:fx ins1 Compressor
:fx ins5 "Tape Saturator"
:fx master Limiter
```

---

### `:bypass` & `:rmfx` — Bypass or Remove Mixer FX
```text
:bypass <ins1..ins16 | master> <1..8>
:rmfx <ins1..ins16 | master> <1..8>
```
- `:bypass` toggles the bypass state of 1-based FX slot `1..8` on the target strip.
- `:rmfx` removes the plugin from 1-based FX slot `1..8` and retires it safely off the audio thread.

**Examples:**
```text
:bypass ins1 1       # Toggle bypass on Insert 1, FX Slot 1
:rmfx ins1 2         # Remove Insert 1, FX Slot 2
:bypass master 1     # Toggle bypass on Master, FX Slot 1
```

---

### `:param` — Set a Plugin Parameter Headlessly
```text
:param <ch | ins1..ins16 | master> <slot> <paramNameOrIdx> <0.0..1.0>
```
Sets any plugin parameter to a normalized value between `0.0` and `1.0` without needing to open a GUI window.
- Use `slot = 0` when targeting a **Channel's instrument plugin** (`<ch>`).
- Use `slot = 1..8` when targeting a **Mixer strip's FX slot** (`ins1..ins16` or `master`).
- `<paramNameOrIdx>` accepts either a parameter name/substring (quote if it has spaces) or its numeric index.

**Examples:**
```text
:param 5 0 Cutoff 0.65            # Channel 5 instrument: Cutoff -> 0.65
:param ins1 1 Threshold 0.4       # Insert 1, FX slot 1: Threshold -> 0.40
:param master 1 "Output Gain" 0.8 # Master, FX slot 1: Output Gain -> 0.80
```

---

### `:pr` & `:browser` — Toggle Docked Panes
```text
:pr
:browser [dir]
```
- `:pr` toggles and focuses the **Piano Roll** pane (equivalent to `gp`).
- `:browser` toggles and focuses the docked **Browser** pane (equivalent to `gb`). Passing an optional `[dir]` opens/indexes that sample folder.

**Examples:**
```text
:pr
:browser
:browser "/home/user/Drum Kits"
```

---

### `:w` / `:save` & `:e` / `:open` — Save & Load Projects
```text
:w [path]
:save [path]
:e <path>
:open <path>
```
- `:w` / `:save` writes the entire project (tempo, pattern length, channels, step masks, Piano Roll notes, mixer routing, faders/pans, and base64-encoded plugin states) to a versioned `.leeos` JSON file. If `[path]` is omitted, it overwrites the current project path.
- `:e` / `:open` loads a `.leeos` JSON project file. Missing sample or plugin paths degrade gracefully with a statusline warning instead of discarding the rest of your project.

**Examples:**
```text
:w beat_01.leeos
:w                           # Quick-save to beat_01.leeos
:e beat_01.leeos
:open "/home/user/projects/trap_140.leeos"
```

---

### `:q` / `:quit` — Exit LeeOsDAW
```text
:q
:quit
```
Cleanly stops audio/MIDI devices and closes LeeOsDAW.

---

**Navigation:** [Wiki Home](Home.md) | [Getting Started](Getting-Started.md) | [Modes & Keybindings](Modes-and-Keybindings.md) | [Piano Roll](Piano-Roll.md) | [Plugins & Workflow](Plugins-and-Workflow.md) | [Mixer & Signal Flow](Mixer-and-Signal-Flow.md)
