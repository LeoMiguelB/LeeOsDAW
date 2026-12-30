# Piano Roll (960 PPQN & FL-Style Slide)

When you want to move beyond 16th-note drum hits into **chords, melodies, hi-hat rolls, and gliding 808 basslines**, open the **Piano Roll** pane. Every channel in the Channel Rack has its own Piano Roll clip with high-resolution **960 PPQN** (pulses per quarter note) timing.

---

## Opening & Focusing the Piano Roll

- Press **`gp`** in `NORMAL` mode (or run `:pr`) to toggle and focus the Piano Roll for the currently selected channel.
- Press **`Ctrl-w j`** / **`Ctrl-w k`** (or **`Ctrl-w w`**) to hop between the **Channel Rack** and **Piano Roll** at any time—or simply click inside the Piano Roll pane.

### How the Piano Roll Interacts with the Step Grid (FL-style unified view)
- **Steps are visible here too:** every active Channel Rack step renders as a **minimum-length, muted note at pitch C4 (60)** at that step's tick — just like FL Studio overlays step data in the Piano Roll. Step-notes are drawn dimmer than authored notes.
- **Both sound together:** a channel plays its step grid **and** its Piano Roll notes simultaneously (like FL's single pattern event list). Entering the same hit as both a step and a note triggers twice — that's your pattern data, so keep one representation per hit.
- **Editing precedence:** **`Enter`** / click acts on an **authored note first** when one sits at the cursor; if the cursor is on a step-note (and no authored note is there), it **toggles that step off** (undoable, exactly like toggling it in the Channel Rack). Visual-mode operators (`y`, `d`, transpose, quantize, resize) affect **authored notes only** — step-notes are never yanked or deleted by them.
- When a channel has Piano Roll notes, its Channel Rack row renders an **FL-style Piano Roll mini-preview** (pitch-scaled bars + live playhead line). Clicking the mini-preview or pressing **`Enter`** on that row opens and focuses its Piano Roll; **`gv`** (`:stepview`) toggles back to raw step buttons.
- **Clear all notes:** `:clearpr [<ch>]` empties the focused (or given) channel's Piano Roll — notes and slides — while leaving the step grid untouched. Undo with `u`.

---

## Timing & Grid Snap (`:snap` / `gs`)

LeeOsDAW runs an exact integer-sample transport at **960 PPQN** (960 ticks per quarter note). Use **`:snap <val>`** or press **`gs`** to cycle snap resolution (shown in the Transport Bar):

| Snap | Ticks | Notes |
| :--- | :---: | :--- |
| `bar` | `3840` | Full 4/4 bar (Playlist default) |
| `1/2` | `1920` | Half note |
| `1/4` | `960` | Quarter note (1 beat) |
| `1/8` | `480` | Eighth note |
| `1/16` | `240` | Sixteenth note (Piano Roll default) |
| `1/32` | `120` | Thirty-second note |
| `1/3` | `640` | Quarter-note triplet |
| `1/6` | `320` | Eighth-note triplet |
| `none` | `15` micro-step | Free movement / unquantized placement |

Every note stores:
- **Start tick** (`>= 0`) and **Duration** in ticks (`>= 1`, default `240`)
- **MIDI pitch** (`0..127`, cursor starts at `C4 = 60`)
- **Velocity** (`0.0..1.0`, default `0.85`)
- **Slide flag** (`true` / `false`)

---

## Keyboard Editing (`NORMAL`, `INSERT` & `VISUAL`)

### `NORMAL` Mode (Precision Editing)
| Keys | Action | Supports Count? |
| :--- | :--- | :---: |
| `h` / `l` | Move time cursor left / right by 1 grid snap | Yes (`4l` = 1 beat) |
| `j` / `k` | Move pitch cursor **down** / **up** by 1 semitone | Yes (`12k` = +1 octave) |
| `Enter` | Insert a note at cursor (or delete if one is already there) | No |
| `x` | Delete note **overlapping** cursor (works from anywhere inside a sustained note) | No |
| `[count]K` / `[count]J` | Transpose note overlapping cursor up/down by `count` semitones (with audition) | Yes |
| `]c` / `[c` | Switch active Piano Roll channel next / prev | No |
| `g<Space>` | Seek playhead to cursor tick and start playback immediately | No |
| `gg` / `G` | Jump to top / bottom pitch row | No |
| `<` / `>` | Shrink / extend note duration by 1 grid snap | Yes (`3>` = +3 snaps) |
| `-` / `=` (or `+`) | Nudge note velocity `-0.05` / `+0.05` | Yes (`4-`) |
| `S` (`Shift+s`) | Toggle **FL-Style Slide** flag on note at cursor | No |
| `p` | Paste yanked Piano Roll notes at cursor | Yes (`3p`) |
| `m` / `s` | Mute / Solo the active channel | No |
| `[` / `]` | Pan the active channel left / right (`±0.05`) | Yes |
| `u` / `Ctrl-r` | Undo / Redo any Piano Roll edit | No |

### `INSERT` Mode (Rapid Melodic Entry)
Press **`i`** inside the Piano Roll to enter `INSERT` mode:
- **`Space` or `Enter`:** Toggle a note at the cursor **and automatically advance right by 1 grid snap** (wrapping at the end of the pattern).
- **`h` / `l` / `j` / `k`:** Move time or pitch cursor without leaving Insert mode.
- **`x`:** Delete note at cursor (does not advance).
- **`Esc`:** Return to `NORMAL` mode.

### `VISUAL` Mode (Chords, Transpose & Quantize)
Press **`v`** inside the Piano Roll to anchor a time/pitch selection box:
- **`[count]h/l/j/k`:** Expand or shrink the selection across ticks and pitches (`0`/`^`/`$` jumps to pattern start/end).
- **`[count]>` / `[count]<`:** **Prolong or shorten** all highlighted notes by `±count * snap` ticks (stays in `VISUAL` mode for iterative tweaking; undoable).
- **`y`:** Yank (copy) all notes inside the selection and return to `NORMAL`.
- **`d` or `x`:** Delete all notes inside the selection and return to `NORMAL`.
- **`[count]K` / `[count]J` (`Shift+k` / `Shift+j`):** Transpose selected notes **`+count` / `-count` semitones** and **stay in `VISUAL` mode** (pitch bounds follow the moved notes).
- **`Ctrl-k` / `Ctrl-j`:** Transpose selected notes **`+12` / `-12` semitones (1 octave)** and **stay in `VISUAL` mode**.
- **`[count]-` / `[count]=` (or `+`):** Nudge velocity on all selected notes by `±0.05 * count` (**stays in `VISUAL` mode**).
- **`Q` (`Shift+q`):** Quantize selected notes to the current grid snap and return to `NORMAL`.
- **`Esc`:** Cancel selection and return to `NORMAL`.

---

## Mouse Interactions, Audition, Scroll/Zoom & Ruler Seek

- **Timed Note Audition:** Clicking the left piano **key strip**, placing a new note, or transposing notes triggers a brief audition (`~180 ms` auto-release `NoteOff`) with zero stuck notes.
- **Drag to Move:** Left-drag an existing note's body (`4 px` threshold) to move pitch and snapped start tick via `cmd::MovePianoRollNote`.
- **Drag Right Edge to Resize:** Left-drag within `6 px` of a note's right edge to resize duration via `cmd::ResizeNote`.
- **Right-Click Delete:** Right-click anywhere on an existing note to delete it cleanly.
- **Viewport Scroll & Zoom:** `Wheel` scrolls pitch vertically, `Shift+Wheel` scrolls timeline horizontally, and `Ctrl+Wheel` zooms the horizontal tick window (auto-follows keyboard cursor).
- **Clickable Bar/Beat Ruler:** Click anywhere on the top bar/beat ruler to seek the playhead immediately (`cmd::SetPlayheadTick`) with zero RT allocations.
- **Ghost Notes (`gG` / `:ghost`):** Notes from other channels in the active pattern render faintly behind the active channel's grid (non-editable, enabled by default). Toggle with **`gG`** in `NORMAL` mode or `:ghost [on|off|toggle]`.
- **Bottom Velocity Stalk Lane:** A `44 px` velocity stalk lane aligned with the Piano Roll time viewport sits beneath the grid (auto-hidden when pane height `< 140 px`). Click or drag any stalk vertically to adjust that note's velocity (`0.01..1.0`) as a single coalesced undo transaction.

---

## FL-Style Slide Notes (`S`)

Inspired by FL Studio's iconic Slide notes, LeeOsDAW lets you glide pitch smoothly without retriggering a sample's attack—essential for modern trap 808s and expressive synth leads.

### How Slide Notes Work

```mermaid
sequenceDiagram
    participant Base as Base Note (C4, 0..960 ticks)
    participant Slide as Slide Note (C5, 480..720 ticks, Slide=ON)
    participant Voice as SamplerVoice / Instrument

    Note over Base,Voice: Tick 0: Base note triggers normally
    Base->>Voice: NoteOn C4 (attack plays once)
    Note over Slide,Voice: Tick 480: Slide note starts (NO retrigger!)
    Slide->>Voice: SlideTarget C5 over 240 ticks
    Voice->>Voice: Smooth exponential pitch glide C4 -&gt; C5
    Note over Slide,Voice: Tick 720: Glide finishes and holds at C5
    Note over Base,Voice: Tick 960: Base note ends
    Base->>Voice: NoteOff
```

1. **Place a sustained base note** (for example, `C4` stretched to 4 steps with `Enter` then `3>`).
2. **Place a second note overlapping the base note** at the target pitch (for example, `C5` starting 2 steps later).
3. **Press `S` (`Shift+s`)** on the target note to toggle its **Slide** flag on.
4. When playback reaches the Slide note:
   - **On a Sampler channel:** Every currently playing voice on that channel glides smoothly in pitch (exponential frequency interpolation in semitones) from its current pitch to the Slide note's pitch over the Slide note's exact duration—**without retriggering the attack**.
   - **On a hosted CLAP / VST3 / LV2 instrument:** Slide emits pitch-glide events over the slide duration.
5. **Short slide note = fast snap glide; long slide note = slow, dramatic bend.**

---

## Keyboard Zoom, Beat/Octave Jumps & Visual `g`-Prefix

- **Zoom**: `zi` / `Ctrl-=` / `Ctrl-+` (zoom in), `zo` / `Ctrl--` (zoom out), `z0` / `Ctrl-0` (reset to 1 bar), `zf` (fit pattern), `zz` (center on cursor).
- **Mid-tier jumps (Normal & Visual, counted)**: `H` / `L` jump `±1 beat` (`960` ticks); `Ctrl-d` / `Ctrl-u` jump `±1 octave` (`±12` semitones).
- **Visual `g`-prefix**: `gs` cycles grid snap and `gg` jumps to top inside Visual mode while extending the selection.
- **Snap re-snapping**: changing snap via `gs` or `:snap` to any non-`none` division rounds `noteTick` to the nearest grid line; switching to `none` preserves the exact tick.

---

## Quick Recipe: 2-Bar Chord Progression + Octave Transpose

1. Set pattern length to 2 bars: `:steps 32`.
2. Focus your synth channel and press **`gp`** to open the Piano Roll.
3. Build a C-minor triad at tick 0:
   - Press `Enter` (`C4`), `3>` (1 beat long).
   - Press `3k` (`D#4`), `Enter`, `3>`.
   - Press `4k` (`G4`), `Enter`, `3>`.
4. Duplicate and transpose the chord:
   - Move to `C4`, tick 0, press `v`, then `7k` to select all three notes, and press `y` to yank.
   - Move to tick `960` (`4l`) and press `p` to paste.
   - Select the pasted chord with `v` + `7k`, then press `Ctrl-k` to jump it up a full octave—or `J` a few times to walk the progression down!

---

**Navigation:** [Wiki Home](Home.md) | [Getting Started](Getting-Started.md) | [Modes & Keybindings](Modes-and-Keybindings.md) | [Plugins & Workflow](Plugins-and-Workflow.md) | [Ex Commands Reference](Ex-Commands-Reference.md) | [Mixer & Signal Flow](Mixer-and-Signal-Flow.md)
