# Ex Commands Reference

Press **`:`** in `NORMAL` mode to open the Command Bar in the statusline, type any command below, and press **`Enter`**.

---

## Conventions & Numbering

- **Case-insensitive:** `:BPM`, `:bpm`, `:Route`, and `:route` all work the same.
- **1-based numbering:** Everything you type uses human-friendly 1-based numbers:
  - **Channels:** `1` through `32` (matches the row number in the Channel Rack).
  - **Patterns:** `1` through `64` (multi-pattern bank).
  - **Playlist Tracks:** `1` through `16`, and **Bars:** `1` through `999`.
  - **Mixer Inserts:** `ins1` through `ins16` (or `1..16` when used as a channel routing destination).
  - **Master Bus:** `master` (or `0` when used as a channel routing destination).
  - **FX Slots:** `1` through `8` on any mixer insert or Master (`0` refers to a channel's instrument plugin in `:param`).
- **Quotes for spaces:** Wrap file paths, plugin queries, pattern names, or channel names containing spaces in `"double quotes"` or `'single quotes'`.

---

## Quick Summary Table

### Transport, Patterns & Channels
| Command | Syntax | Valid Ranges / Values |
| :--- | :--- | :--- |
| **Tempo** | `:bpm <value>` | `20.0` .. `999.0` (decimals allowed) |
| **Pattern Length** | `:steps <count>` | Integer `>= 1` (16th-note steps, no fixed 64-step cap) |
| **Select Pattern** | `:pat <idx> [name]` | `idx`: `1..64`; optional pattern name |
| **Clone Pattern** | `:patclone [<idx> [name]]` | Clone pattern `<idx>` (active when omitted) into the first free slot and select it; undoable |
| **Delete Pattern** | `:patdel <idx>` | Tombstone pattern `<idx>` (indices stay stable; its playlist clips are removed; last pattern refused); undoable |
| **Rename Pattern** | `:patrename [<idx>] <name>` | Rename pattern `<idx>` (active when omitted); non-empty, undoable |
| **Clear Piano Roll** | `:clearpr [<ch>]` | Clear all unified notes, step hits, and slides on channel `<ch>` (focused when omitted); undoable (also in `/` and Channel Rack menu) |
| **Channel Pitch** | `:pitch [<ch>] <semitones>` | Sampler transpose `-48..+48` (focused channel when omitted); undoable, persists in `.leeos` |
| **Transport Mode** | `:mode <pat\|song>` | `pat` / `pattern` or `song` / `playlist` |
| **Add Channel** | `:add [name]` | Up to `32` total channels |
| **Delete Channel** | `:delch [ch]` | Deletes channel across all patterns (refuses last remaining channel); undoable |
| **Clone Channel** | `:clonech [ch]` | Clones channel settings, sample or fresh instrument plugin instance, and all pattern data below source; undoable |
| **Move Channel** | `:movech <from> <to>` | Reorders channel across all patterns and remaps channel-targeted automation clips; undoable |
| **Rename Channel** | `:rename [ch] <name>` | `ch`: `1..32` (defaults to focused channel); non-empty, undoable |
| **Grid Snap** | `:snap [pr\|pl] <val>` | `bar`, `1/2`, `1/4`, `1/8`, `1/16`, `1/32`, `1/3`, `1/6`, `none` |
| **Toggle Step View** | `:stepview` | Toggle Channel Rack auto PR mini-preview vs. raw step grid (`gv`) |
| **Load Sample** | `:load [ch] [path]` | No path opens **Sample Picker**; `:load! [ch]` opens native OS dialog; supports WAV, AIFF, FLAC, OGG |
| **Sample Picker** | `:pick [ch\|os]` / `:samples` | Open floating Neovim-style Sample Picker targeting focused channel, or focused Playlist track & bar when Playlist is focused (`os` opens native OS file dialog) |
| **Library Roots** | `:roots [list\|add [dir]\|rm <idx>]` | Manage persistent sample roots shared by Sample Picker & Browser (`browser_roots.json`) |
| **Cut Self** | `:cutself <ch> [mode]` | `ch`: `1..32`; `mode`: `on`, `off`, or `toggle` (default) |
| **Fill Steps** | `:fill [<ch>] <every\|clear> [<offset>] [mode]` | FL-style preset: `every`: `1..64` (`2` = hats); `offset`: `0..<every`; `mode`: `replace` (default), `add`, `toggle`; `clear` empties the channel. Undoable (`F`, right-click row, or `/` palette) |

### Playlist, Automation & STFT Stretch
| Command | Syntax | Valid Ranges / Values |
| :--- | :--- | :--- |
| **Toggle Playlist** | `:playlist` | No arguments (same as `ga`) |
| **Place Pattern Clip** | `:clip pat <track> <bar> <patIdx> [bars]` | `track`: `1..16`; `bar`: `1..999`; `patIdx`: `1..64`; `bars`: `1..256` (default `1`) |
| **Place Audio Clip** | `:clip audio <track> <bar> <path> [ins]` | `track`: `1..16`; `bar`: `1..999`; `ins`: `master` or `ins1..ins16` (default `master`) |
| **Add Automation Clip** | `:auto [pan] <track> <bar> <bars> <target> <start> <end>` | Gain ramp by default; `pan` prefix creates a pan lane. `track`: `1..16`; `bar`: `>= 1`; `bars`: `1..256`; `target`: `ins1..ins16` or `master`; values: `0.0..1.0` |
| **Configure Stretch** | `:stretch [clipId] <on\|off> [ratio] [semi] [origBpm]` | Omit `clipId` to target cursor Audio clip; `ratio`: `0.25..4.0`; `semi`: `-24..+24`; `origBpm`: `0..999` |
| **Fit Audio Clip** | `:fit <bars>` | Stretch Audio clip under Playlist cursor to exact bar length (`0.125..256.0`), clamped to `[0.25x, 4.0x]`, auto-stamps `originalBpm` |
| **Clip Route** | `:cliproute [clipId] <master\|ins1..ins16>` | Undoable; omit `clipId` to target cursor Audio clip |
| **Clip Gain** | `:clipgain [clipId] <-60..+12>` | Undoable; gain in dB; omit `clipId` to target cursor Audio clip |

### Mixer, Sends & Sidechain
| Command | Syntax | Valid Ranges / Values |
| :--- | :--- | :--- |
| **Route Channel** | `:route <ch> <dest>` | `ch`: `1..32`; `dest`: `master`, `0`, `1..16`, `ins1..ins16` |
| **Route Mixer Insert** | `:route <insU> <dest>` | `insU`: `ins1..ins16`; `dest`: `ins1..ins16` or `master` |
| **Parallel Send** | `:send <insU> <dest> <gainDb> [pre\|post]` | `insU`: `ins1..ins16`; `dest`: `ins1..ins16` or `master`; `gainDb`: `-60.0..+6.0`; default `post` |
| **Remove Send** | `:rmsend <insU> <insV\|master>` | Undoable; guards sole Master route, restores Master route if non-Master removal leaves no output |
| **Ghost Notes** | `:ghost [on\|off\|toggle]` | Toggle non-editable Piano Roll ghost notes from other channels (default on) |
| **Sidechain Route** | `:sidechain <insU> <insV>` | `insU`, `insV`: `ins1..ins16` (zero-bleed auxiliary key input) |
| **Set Volume** | `:vol <target> <dB>` | `target`: `<ch>`, `ins1..ins16`, `master`; `dB`: `-60.0` .. `+6.0` |
| **Set Pan** | `:pan <target> <pan>` | `target`: `<ch>`, `ins1..ins16`, `master`; `pan`: `-1.0` .. `+1.0` |

### Recording & Offline Export
| Command | Syntax | Valid Ranges / Values |
| :--- | :--- | :--- |
| **Arm Insert** | `:arm <ins1..ins16\|off>` | `ins1..ins16` to arm, or `off` / `0` to disarm |
| **Toggle Recording** | `:rec [path]` | Starts/stops live recording to WAV (auto-imports onto Playlist) |
| **Offline Export** | `:export [path] [32f\|16b]` / `:export! [32f\|16b]` | `32f` (default) or `16b` (TPDF dither); opens native OS Save dialog when path omitted or `!` used |

### Plugins & FX Chains
| Command | Syntax | Valid Ranges / Values |
| :--- | :--- | :--- |
| **Scan Plugins** | `:scan [dir]` | Optional directory (default: standard Linux CLAP/VST3/LV2 paths) |
| **Load Instrument** | `:plugin <ch> <query>` | `ch`: `1..32`; `query`: plugin name or substring |
| **Append Mixer FX** | `:fx <strip> <query>` | `strip`: `ins1..ins16` or `master`; up to 8 FX slots |
| **Toggle FX Bypass** | `:bypass <strip> <slot>` | `strip`: `ins1..ins16` or `master`; `slot`: `1..8` |
| **Remove FX** | `:rmfx <strip> <slot>` | `strip`: `ins1..ins16` or `master`; `slot`: `1..8` (also `x` in Mixer; `J`/`K` reorder via `cmd::ReorderMixerFx`) |
| **Set Plugin Param** | `:param <target> <slot> <param> <val>` | `slot`: `0` (instrument) or `1..8` (FX); `val`: `0.0` .. `1.0` (selecting a `param:` item in `/` prefills this command) |
| **Plugin Sandbox Mode** | `:sandbox <per-plugin\|shared\|off>` | Default `per-plugin` (applies to newly loaded plugins) |
| **Plugin Editor Mode** | `:editor <attach\|detach\|toggle>` | Default `attach` (centered overlay following DAW); `detach` makes a normal top-level window |
| **Reload Plugin** | `:reload [target [slot]]` | Focused target if omitted, or `<ch>`, `ins1..ins16`, `master` |

### Panes, Project Files & App
| Command | Syntax | Valid Ranges / Values |
| :--- | :--- | :--- |
| **Toggle Piano Roll** | `:pr` | No arguments (same as `gp`) |
| **Toggle Browser** | `:browser [dir]` | Optional sample directory path (same as `gb`) |
| **Save Project** | `:w [path]` / `:w!` or `:save [path]` | Project folder (or `.leeos` JSON v3 inside folder); copies external media into `samples/` and opens Save As dialog when untitled or `:w!` |
| **Open Project** | `:e [path]` / `:e!` or `:open [path]` | Project folder or `.leeos` JSON file (v1, v2, or v3); opens Open Project dialog when path omitted or `:e!` |
| **Auto-Save** | `:autosave [on\|off\|interval <sec>\|status\|list\|recover [index]]` | Non-destructive rolling snapshots in `<configDir>/autosaves/`; default ON, `60s` (`5..3600`), cap `10` |
| **Quit** | `:q` / `:quit`, `:q!` / `:quit!`, `:wq` | No arguments (`:q` prompts when dirty; `:q!` discards; `:wq` saves then quits) |

---

## Detailed Command Reference

### `:bpm` — Set Project Tempo
```text
:bpm <20..999>
```
Changes the transport tempo in beats per minute (supports decimals). Audio clips with BPM-locked STFT Stretch (`origBpm > 0`) automatically follow tempo changes in real time.

**Examples:**
```text
:bpm 128
:bpm 92.5
:bpm 140
```

---

### `:steps` — Set Pattern Length
```text
:steps <n>
```
Sets how many 16th-note steps are in the active pattern loop (default is `16`, i.e., 1 bar of 4/4 = `3840` ticks at 960 PPQN).

**Examples:**
```text
:steps 16    # 1 bar (default)
:steps 32    # 2 bars
:steps 64    # 4 bars
:steps 128   # 8 bars
:steps 12    # 3/4 or triplet-feel loop
```

---

### `:pat` — Select or Rename a Pattern
```text
:pat <1..64> [name]
```
Switches the Channel Rack and Piano Roll to Pattern `<1..64>` (creating it if it doesn't exist yet). Provide an optional `[name]` to label the pattern.

**Examples:**
```text
:pat 1 "Intro Drums"
:pat 2 "Main Hook"
:pat 3 Fill
:pat 1
```

---

### `:mode` — Switch Pattern vs. Song Transport Mode
```text
:mode <pat | song>
```
Switches playback between **Pattern** mode (`pat` / `pattern`, looping only the active pattern) and **Song** mode (`song` / `playlist`, playing the full Playlist arrangement). Equivalent to pressing `Ctrl-t`.

**Examples:**
```text
:mode song
:mode pat
```

---

### `:playlist` — Toggle Docked Playlist Pane
```text
:playlist
```
Toggles and focuses the 16-track **Playlist** pane (equivalent to pressing `ga`).

---

### `:clip` — Place Pattern or Audio Clips on the Playlist
`:clip` has two forms:

#### 1. Place / Toggle a Pattern Clip
```text
:clip pat <track 1..16> <bar 1..999> <patIdx 1..64> [bars 1..256]
```
Places (or toggles off if identical) a Pattern clip referencing `<patIdx>` on `<track>` starting at `<bar>`, spanning `[bars]` bars (defaults to `1` bar).

**Examples:**
```text
:clip pat 1 1 1 4      # Track 1, Bar 1: Pattern 1 for 4 bars
:clip pat 1 5 2 1      # Track 1, Bar 5: Pattern 2 for 1 bar
```

#### 2. Place an Audio Clip
```text
:clip audio <track 1..16> <bar 1..999> <path> [master | ins1..ins16]
```
Decodes an audio file (WAV, AIFF, FLAC, OGG) asynchronously into RAM, inserts an immediate placeholder clip with `[Loading...]`, renders a normalized 64-bin waveform once decoded, and routes it to the specified mixer insert (defaults to `master` / `0`, matching FL Studio).

**Examples:**
```text
:clip audio 2 1 /path/to/drum_loop.wav
:clip audio 3 9 "/home/user/vocals/chorus lead.wav" ins6
```

---

### `:auto` — Add an Automation Clip
```text
:auto <track 1..16> <bar >=1> <bars 1..256> <ins1..ins16 | master> <startVal 0..1> <endVal 0..1>
```
Creates a piecewise-linear **Automation clip** on `<track>` starting at `<bar>` for `<bars>` bars, smoothly ramping the target mixer strip's gain from `<startVal>` to `<endVal>` (normalized `0.0` to `1.0`).

**Examples:**
```text
:auto 4 1 4 ins5 0.0 1.0      # 4-bar fade-in on Insert 5
:auto 4 17 2 master 1.0 0.0   # 2-bar master fade-out at Bar 17
```

---

### `:stretch` — Configure Real-Time STFT Stretch on an Audio Clip
```text
:stretch <clipId> <on | off> [ratio 0.25..4.0] [semitones -24..+24] [origBpm 0..999]
```
Enables or disables LeeOsDAW's 0 ms RAM-read-ahead **STFT phase-vocoder** on an Audio clip:
- **`ratio`:** Time-stretch multiplier (`0.5` = half length / double speed, `1.0` = original length, `2.0` = double length / half speed). Default `1.0`.
- **`semitones`:** Independent pitch shift in semitones (`-24.0` to `+24.0`). Default `0.0`.
- **`origBpm`:** Set to `0` (default) for manual `ratio`, or set to the sample's original tempo (e.g., `128`) to automatically BPM-lock the clip to the project tempo.

**Examples:**
```text
:stretch 1 on 1.5                # Stretch clip 1 to 1.5x duration (pitch unchanged)
:stretch 1 on 1.0 7              # Pitch-shift clip 1 up +7 semitones (length unchanged)
:stretch 2 on 1.0 0 128          # Lock a 128 BPM loop to the current project BPM
:stretch 1 off                   # Disable stretching on clip 1
```

### `:fit` — Fit Cursor Audio Clip to Exact Bar Count
```text
:fit <bars 0.125..256.0>
```
Stretches the Audio clip under the Playlist cursor using pitch-preserving STFT stretch, multiplicative ratio scaling clamped to `[0.25x, 4.0x]` (clamping clip duration to the achievable range), and automatic `originalBpm` stamping when unset.
```text
:fit 4      # Fit Audio clip to exactly 4 bars
:fit 2.5    # Fit Audio clip to 2.5 bars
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

### `:rename` — Rename an Existing Channel
```text
:rename [ch 1..32] <name>
```
Renames the specified 1-based channel (or the focused channel if omitted). Undoable (`u` / `Ctrl-r`) and persisted in `.leeos` v2 JSON. Normal-mode **`R`** opens the Command Bar prefilled with `:rename <ch> `.

**Examples:**
```text
:rename 1 "Punch Kick"
:rename Sub 808
```

---

### `:snap` — Configure Timeline Grid Snap
```text
:snap [pr | pl] <bar | 1/2 | 1/4 | 1/8 | 1/16 | 1/32 | 1/3 | 1/6 | none>
```
Sets the grid snap resolution for **Piano Roll** (`pr`, default `1/16` = `240` ticks) or **Playlist** (`pl`, default `bar` = `3840` ticks). Omit `pr|pl` to update the currently focused timeline pane. `gs` cycles snap in `NORMAL` mode.

**Examples:**
```text
:snap 1/8
:snap pr 1/3
:snap pl 1/2
:snap none
```

---

### `:stepview` — Toggle Channel Rack Step Grid vs. Piano Roll Mini-Preview
```text
:stepview
```
Toggles between FL-style automatic Piano Roll mini-previews on channels containing Piano Roll notes (default) and the raw discrete step-button grid. Equivalent to **`gv`** in `NORMAL` mode.

---

### `:qwerty` — Toggle or Configure QWERTY Piano (`PLAY` Mode)
```text
:qwerty
:qwerty scale <chromatic|major|minor|harmonic_minor|pentatonic_major|pentatonic_minor|blues|dorian|mixolydian>
:qwerty root <C|C#|...|B>
:qwerty oct <0..8>
:qwerty vel <1..127>
```
With no arguments, toggles FL Studio–style **`PLAY`** mode (equivalent to **`Ctrl-t`**). With sub-arguments, sets the active scale lock preset, root pitch class, base octave (`0..8`, default `4`), or live velocity (`10..127`, default `100`), cleanly releasing held notes on mapping changes.

**Examples:**
```text
:qwerty
:qwerty scale minor
:qwerty root F#
:qwerty oct 3
:qwerty vel 110
```

---

### `:midirec` — Toggle Live MIDI Recording into Piano Roll
```text
:midirec [on|off|toggle]
```
Arms or disarms live MIDI recording into the active channel's `PianoRollClip` (equivalent to **`Ctrl-r`** in `PLAY` mode or when focused on Channel Rack / Piano Roll). While playing, live QWERTY or hardware MIDI notes are quantized to the active Piano Roll snap (or left unquantized when `:snap none`) and recorded undoably on key release. During count-in, notes remain audible for live monitoring but are excluded from the take until the transport reaches its start position.

---

### `:load` — Load an Audio Sample into a Channel (or Open Picker / OS Dialog)
```text
:load [ch] [path]
:load! [ch]
```
- `:load` or `:load <ch>` opens the floating Neovim-style **Sample Picker** targeting the focused channel (or `<ch>`).
- `:load!`, `:load! <ch>`, or `:load <ch>!` opens the non-blocking native OS file picker dialog.
- `:load <ch> <path>` decodes an audio file asynchronously in the background and swaps it into channel `<ch>` (`1..32`). Supports **WAV, AIFF, FLAC, and Ogg Vorbis**. Tip: paste paths directly with **`Ctrl-v`** / **`Ctrl-Shift-v`** / **`Shift-Insert`**.

**Examples:**
```text
:load
:load 2
:load!
:load 1 /home/user/samples/kick.wav
:load 2 "./drums/snare_tight.flac"
:load 4 "/home/user/My 808s/spinz 808.wav"
```

---

### `:pick` / `:samples` — Open Floating Sample Picker
```text
:pick [ch | os]
:samples [ch | os]
```
Opens the Neovim-style floating **Sample Picker** modal targeting the focused channel (or `<ch>`), or targeting the **Playlist** cursor (`Master` routing) when the Playlist is focused; `os` launches the native OS file dialog directly. Equivalent to **`gf`** in `NORMAL` mode.

---

### `:roots` — Manage Persistent Sample Library Roots
```text
:roots [list]
:roots add [dir]
:roots rm <1..N>
```
Persists sample library root directories to `~/.config/LeeOsDAW/browser_roots.json` (shared between the floating Sample Picker and the docked Browser pane). Running `:roots add` without a directory opens the native OS folder chooser.

**Examples:**
```text
:roots
:roots add "/home/user/My Drums"
:roots add
:roots rm 1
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
Re-routes an insert's output into another insert (for example, grouping Kick + Snare + Hat into a Drum Bus on `ins5`) or back to `master`. Feedback loops are automatically rejected.

**Examples:**
```text
:route ins1 ins5     # Kick insert -> Drum Bus (Insert 5)
:route ins2 ins5     # Snare insert -> Drum Bus (Insert 5)
:route ins3 ins5     # Hat insert -> Drum Bus (Insert 5)
:route ins5 master   # Drum Bus -> Master
```

---

### `:send` — Add or Update a Parallel Mixer Send
```text
:send <ins1..ins16> <ins1..ins16 | master> <gainDb -60..+6> [pre | post]
```
Creates (or updates) a weighted parallel send from source insert `<insU>` to destination `<insV>` or `master`, keeping the source insert's main routing intact.
- **`post`** (default): Post-fader send—follows the source strip's fader/pan (ideal for reverb/delay buses).
- **`pre`**: Pre-fader send—tapped right after the source strip's FX chain, independent of the source fader (ideal for parallel compression or headphone cue mixes).
- Parallel sends are fully covered by cycle detection and automatic multi-path PDC.

**Examples:**
```text
:send ins2 ins10 -6.0 post     # Send Snare (ins2) to Reverb bus (ins10) at -6 dB post-fader
:send ins1 ins11 0.0 pre       # Send Kick (ins1) to Parallel Comp (ins11) at 0 dB pre-fader
```

---

### `:sidechain` — Add a Zero-Bleed Sidechain Route
```text
:sidechain <ins1..ins16> <ins1..ins16>
```
Routes audio from source insert `<insU>` into the **auxiliary sidechain input** of destination insert `<insV>` without bleeding any audible signal into `<insV>`'s main audio sum. Cycle detection and PDC alignment apply automatically.

**Examples:**
```text
:sidechain ins1 ins4    # Key the 808 compressor on ins4 from the Kick on ins1
:sidechain ins1 ins5    # Key a synth pad bus on ins5 from the Kick on ins1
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

### `:fill` — FL-Style Step Fill Presets

```text
:fill [<ch>] <every | clear> [<offset>] [replace | add | toggle]
```

Fills a channel's step grid with a periodic preset, mirroring FL Studio's Channel Rack **Fill each N steps** menu. `<every>` is the interval in steps (`1` = every step, `2` = classic closed-hat 8ths in 16 steps, `3` = triplet feel, `4` = quarter notes). Without `<ch>` the **focused channel** is filled. `<offset>` (0-based, `0 <= offset < every`) shifts the hits for offbeat patterns. Modes: `replace` (default — other steps in the pattern turn off), `add` (existing steps are kept), `toggle` (hits flip). `clear` empties the channel. All forms are **undoable** (`u`).

The same presets are available without typing: **`F`** in `NORMAL` (Channel Rack) fills every **2** steps, **`<count>F`** fills every `<count>` steps (e.g. `3F`), **`F`** in `VISUAL` fills the selected channel/step range starting at the selection's first step, **right-click** a channel row for the FL-exact menu (**Fill each 2 / 4 / 8 steps**), or pick **Fill every 2 / 4 / 8 steps** (or **Clear Channel Steps**) in the `/` fuzzy palette.

**Examples:**
```text
:fill 2              # Focused channel: hits on every 2 steps (hats)
:fill 3 2            # Channel 3: every 2 steps
:fill 3 4            # Channel 3: every 4 steps (quarter notes)
:fill 2 4 2 add      # Channel 2: every 4 steps starting on step 3, keep existing steps
:fill 3 clear        # Channel 3: empty grid
:fill 2 toggle       # Focused channel: flip every 2nd step
```

---

### `:clearpr` — Clear All Unified Notes & Step Hits on a Channel
```text
:clearpr [<ch>]
```
Empties the unified `PianoRollClip` (step hits, melodic notes, **and** slides) of channel `<ch>` (`1..32`), or the **focused channel** when omitted — matching `:fill [<ch>] clear`, `/` → **Clear Piano Roll (:clearpr)**, and the Channel Rack right-click menu. Undoable with `u`, and logged under `INFO [edit]` in `leeosdaw.log`.

**Examples:**
```text
:clearpr          # Clear the focused channel's Piano Roll
:clearpr 3        # Clear Channel 3's Piano Roll only
```

---

### `:pitch` — Sampler Channel Pitch Transpose
```text
:pitch [<ch>] <semitones>
```
Sets a sampler channel's pitch transpose in semitones (`-48..+48`; focused channel when `<ch>` is omitted). Applies at **trigger time** — already-sounding voices keep their tuning, pitch slides follow the live value — and plugin-instrument channels are unaffected (their pitch comes from note events). Undoable and persisted in `.leeos` projects.

**Examples:**
```text
:pitch -12        # Focused channel: one octave down
:pitch 4 -5       # Channel 4: down a perfect fourth
:pitch 2 12       # Channel 2: one octave up
```

---

### `:patclone` / `:patdel` / `:patrename` — Pattern Bank Management
```text
:patclone [<idx> [name]]
:patdel <idx>
:patrename [<idx>] <name>
```
FL-style pattern bank operations, all undoable:
- `:patclone` copies pattern `<idx>` (or the **active** pattern when omitted) into the **first free slot** and selects the copy. Without a name, the copy gets "`<source name> copy`".
- `:patdel` **tombstones** pattern `<idx>`: other pattern indices and their playlist clips stay stable, clips that referenced the deleted pattern are removed, deleting the last remaining pattern is refused, and deleting the active pattern falls back to the first remaining one. Selecting a tombstoned slot later revives it as a fresh empty pattern.
- `:patrename` renames pattern `<idx>` (or the active pattern when omitted).

**Examples:**
```text
:patclone                 # Clone the active pattern
:patclone 2 "Hook"        # Clone pattern 2 into the first free slot as "Hook"
:patdel 4                 # Delete pattern 4 (tombstone; clips referencing it removed)
:patrename "Final Chorus" # Rename the active pattern
:patrename 3 Verse        # Rename pattern 3 to "Verse"
```

---

### `:auto pan` — Pan Automation Lanes
```text
:auto pan <track> <bar> <bars> <insN|master> <startVal> <endVal>
```
Creates a two-point **pan** automation clip (normalized `0.0..1.0` mapping to `-1..+1` during Song playback); bare `:auto ...` keeps creating gain ramps with unchanged syntax.

**Examples:**
```text
:auto pan 2 1 4 ins1 1.0 0.0   # Track 2: sweep insert 1 right-to-left over 4 bars
:auto pan 1 1 2 master 0.5 1.0 # Track 1: drift Master toward the right
```

---

### `:arm` & `:rec` — Arm Insert & Record Live Audio
```text
:arm <ins1..ins16 | off>
:rec [path]
```
- `:arm` arms a mixer insert (`ins1`..`ins16`) to capture live hardware audio input, or disarms recording with `off` (or `0`).
- `:rec [path]` starts live recording if stopped, or stops recording if currently active. Captured audio streams lock-free through a pre-allocated ring buffer to a background disk writer and is automatically imported onto the Playlist as an Audio clip when you stop.

**Examples:**
```text
:arm ins6
:rec vocal_take1.wav     # Start recording to vocal_take1.wav
:rec                     # Stop recording & auto-import onto Playlist
:arm off                 # Disarm recording
```

---

### `:export` — Offline WAV Bounce
```text
:export <path> [32f | 16b]
```
Renders your Song (in `SONG` mode) or active Pattern (in `PAT` mode) faster than real time on an isolated headless render pass, automatically flushing any Mixer PDC latency tail:
- **`32f`** (default): 32-bit IEEE floating-point stereo WAV (full headroom for mastering or stem exchange).
- **`16b`**: 16-bit signed PCM stereo WAV with deterministic **TPDF dithering** (CD / streaming-ready).

**Examples:**
```text
:export master_32f.wav
:export master_32f.wav 32f
:export "release_mix_16bit.wav" 16b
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

### `:sandbox` — Configure Out-of-Process Plugin Isolation
```text
:sandbox <per-plugin | shared | off>
```
Sets the isolation policy for newly loaded live plugins:
- **`per-plugin`** (default): One isolated `leeos_plugin_host` subprocess per plugin instance.
- **`shared`**: One shared `leeos_plugin_host` subprocess across sandboxed plugins (lower RAM; crashes still never kill LeeOsDAW).
- **`off`**: Legacy in-process hosting (zero IPC overhead).

**Examples:**
```text
:sandbox per-plugin
:sandbox shared
:sandbox off
```

---

### `:metronome` — Toggle Metronome Click
```text
:metronome [on | off | toggle]
```
Toggles the RT-safe synthesized metronome click (accented downbeat + regular beats).

**Examples:**
```text
:metronome
:metronome on
:metronome off
```

---

### `:countin` — Set Metronome Count-In Bars
```text
:countin <0..8>
```
Sets the number of count-in bars before playback/recording (0 disables). With
the metronome enabled (`:metronome on`), pressing play or record first plays
that many bars of metronome clicks — one click per beat, accented on the
downbeat — while the transport clock runs through the pre-roll. Pattern/song
playback (and any recording capture, audio or MIDI) starts only when the
count-in ends, in sync at the transport start position. Live MIDI remains
audible for monitoring during pre-roll, but live MIDI recording excludes
notes played early in the count-in bar. Live MIDI notes played within the
final pre-downbeat pickup window (1 sixteenth note / 240 ticks before
count-in ends, 125 ms at 120 BPM) or during the boundary audio block are
captured and snapped to the transport start tick (tick `0` from bar 1). With
the metronome off, count-in is disabled and playback starts immediately.

Cancelling: pause or `:metronome off` during count-in jumps to the start
position and the pattern plays immediately (resume does not re-run the
pre-roll); stop/seek discard the pre-roll; changing `:countin` mid-count-in
restarts the pre-roll at the new length from the same start position.

**Examples:**
```text
:countin 2
:countin 0
```

---

### `:help` — Open In-DAW Help Overlay
```text
:help [page]
```
Opens the in-DAW help overlay (same as `F1`, or `?` in `NORMAL` mode) at the given 1-based page number (default: first page). Embedded Markdown pages render with native heading, list, bold-span, and table formatting; long content wraps to the overlay width. Inside `HELP` mode, `j`/`k` (counts allowed), `Ctrl-d`/`Ctrl-u`, and the mouse wheel scroll rendered rows, including wrapped continuations; `gg`/`G` jump to their bounds, and `h`/`l` change pages. Press `q`/`Esc`/`F1` to close. See [Modes & Keybindings](Modes-and-Keybindings.md).

**Examples:**
```text
:help
:help 3
```

---

### `:editor` — Switch Plugin GUI Attached (Overlay) vs. Detached Mode
```text
:editor <attach | detach | toggle>
```
Controls how plugin editor windows (CLAP, VST3, LV2 — both sandboxed and in-process) are positioned and managed:
- **`attach` (default)**: Centers the plugin editor over the DAW window, follows DAW moves/resizes via `SetEditorBounds` IPC, keeps `alwaysOnTop`, and sets OS transient-parent hints (`WM_TRANSIENT_FOR` on X11, `GWLP_HWNDPARENT` on Windows).
- **`detach`**: Clears transient-parent hints and `alwaysOnTop` so the plugin GUI becomes a normal movable/tilable top-level window.
- **`toggle`**: Switches between Attached and Detached (same as `Ctrl-Shift-d` or the plugin window's **Detach/Attach** header button).

**Examples:**
```text
:editor attach
:editor detach
:editor toggle
```

---

### `:reload` — Respawn a Crashed or Active Sandboxed Plugin
```text
:reload [ch | ins1..ins16 | master [slot]]
```
Spawns a replacement worker for the specified plugin (or the currently focused Channel Rack / Mixer slot when omitted) and restores its last cached state bytes. Equivalent to **`gr`** in `NORMAL` mode.

**Examples:**
```text
:reload
:reload 1
:reload ins1 1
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
- `:w` / `:save` writes the entire project (tempo, all patterns, channels, step masks, Piano Roll notes, Playlist clips, STFT Stretch settings, automation clips, mixer routing, sends/sidechain, faders/pans, and base64-encoded plugin states) to a `.leeos` JSON **schema v2** file. If `[path]` is omitted, it overwrites the current project path.
- `:e` / `:open` loads a `.leeos` JSON project file. Both **v2** and legacy **v1** projects load seamlessly (v1 projects are automatically migrated into Pattern 1 with post-fader edges). Missing sample or plugin paths degrade gracefully with a statusline warning.

**Examples:**
```text
:w song_01.leeos
:w                           # Quick-save to song_01.leeos
:e song_01.leeos
:open "/home/user/projects/trap_140.leeos"
```

---

### `:autosave` — Configure Periodic Phantom Auto-Save & Recover Snapshots
```text
:autosave
:autosave status
:autosave on
:autosave off
:autosave interval <seconds>
:autosave list
:autosave recover [index]
```
- **Enabled by default** with a **60-second** interval (`[5, 3600]` seconds) and a **10-snapshot** rolling retention cap.
- Configuration persists in `<configDir>/autosave.json` alongside `paths.json`.
- Snapshots are written atomically to `<configDir>/autosaves/` (never overwriting your active `.leeos` project file, and covering both saved and untitled projects) as raw JSON snapshots without duplicating media subfolders.
- Writes are **dirty-gated** (skipped when nothing has changed since the last autosave or manual `:w`) and **deferred** while audio recording or offline export is active. All serialization and file I/O run strictly on the message thread.
- No startup recovery popup dialog is ever shown. Recover manually via `:autosave list` + `:autosave recover [index]` (1-based newest-first; defaults to `1`) or by opening any `.leeos` snapshot with `:e <path>` / the Open Project dialog. Recovering clears the active project path so a subsequent `:w` prompts Save As instead of overwriting the rolling snapshot.

```mermaid
flowchart LR
    Edit["Project mutation"] --> Dirty["Dirty flag set"]
    Dirty --> Tick["Message-thread timer tick"]
    Tick --> Guard{"Recording or exporting?"}
    Guard -- "Yes" --> Defer["Defer until idle"]
    Guard -- "No" --> Due{"Enabled and interval elapsed?"}
    Due -- "No" --> Wait["Keep waiting"]
    Due -- "Yes" --> Write["Write atomic snapshot to autosaves/"]
    Write --> Prune["Prune oldest beyond cap (10)"]
```

**Examples:**
```text
:autosave status
:autosave interval 30
:autosave off
:autosave on
:autosave list
:autosave recover 1
```

---

### `:q` / `:quit` / `:q!` / `:wq` — Exit LeeOsDAW

```text
:q
:quit
:q!
:quit!
:wq
```
- **`:q` / `:quit`** — Cleanly stops audio/MIDI devices and closes LeeOsDAW. If the project has unsaved changes (`*` in the window title), opens the in-app **Unsaved Changes** confirmation modal offering **Save & Quit** (`s`), **Discard & Quit** (`d`), and **Cancel** (`c` / `Esc`). Window close and OS quit follow the same guard.
- **`:q!` / `:quit!`** — Force-quits immediately without prompting, discarding any unsaved changes.
- **`:wq`** — Saves the current project (opening Save As if untitled) and quits only if the save succeeds.

---

**Navigation:** [Wiki Home](Home.md) | [Getting Started](Getting-Started.md) | [Modes & Keybindings](Modes-and-Keybindings.md) | [Piano Roll](Piano-Roll.md) | [Playlist & Stretch](Playlist-and-Stretch.md) | [Plugins & Workflow](Plugins-and-Workflow.md) | [Recording & Export](Recording-and-Export.md) | [Mixer & Signal Flow](Mixer-and-Signal-Flow.md)

## Paths Manager & Unified Directory Picker Commands

| Command | Description |
| :--- | :--- |
| `:paths [1\|2\|3]` | Open the floating 3-tab Paths Manager modal (`PATHS` mode). Optionally jump directly to tab `1` (Plugin Paths), `2` (Sample Roots), or `3` (Recordings & Export). |
| `:pluginpaths [list\|add [dir]\|rm <idx>\|toggle <idx>]` | Manage persistent plugin search directories in `~/.config/LeeOsDAW/paths.json`. Default OS paths cannot be removed; disable them with `toggle`. |
| `:scan!` | Open the Unified Directory Picker to choose a folder, save it as an enabled custom plugin path, and scan it immediately. |
| `:scan <dir>` | Auto-save `<dir>` as an enabled custom plugin path in `paths.json` (deduplicated) and scan it immediately. |
| `:browser!` | Open the Unified Directory Picker to choose a folder and open the docked Browser at that folder. |
| `:roots add` | Open the Unified Directory Picker (with `Ctrl-o` OS fallback) to add a Sample Root. |
