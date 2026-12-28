# Modes & Keybindings

LeeOsDAW uses a clean, 6-mode Vim-inspired keyboard system. Look at the colored badge in the bottom-left corner of the **Statusline** to see which mode you're in at any time.

---

## The Golden Rule: `Esc` Is Your Safety Net

Pressing **`Esc`** from *any* mode always:
1. Returns you immediately to **`NORMAL`** mode.
2. Cancels any half-typed count, `Ctrl-w` or `g` prefix, visual selection, `:` command, or `/` fuzzy search.
3. Sends **All Notes Off** if you were in `PLAY` mode so a note never gets stuck.

---

## Mode State Diagram

```mermaid
stateDiagram-v2
    [*] --> NORMAL
    NORMAL --> INSERT : i (Step / Note Entry)
    NORMAL --> PLAY : P / Shift+p (QWERTY Piano)
    NORMAL --> VISUAL : v (Block Select)
    NORMAL --> COMMAND : : (Ex Command Bar)
    NORMAL --> PALETTE : / (Fuzzy Search)

    INSERT --> NORMAL : Esc
    PLAY --> NORMAL : Esc (All Notes Off)
    VISUAL --> NORMAL : Esc / y / d / x / K / J / Ctrl-k / Ctrl-j / Q
    COMMAND --> NORMAL : Enter / Esc
    PALETTE --> NORMAL : Enter / Esc
```

---

## The 6 Modes at a Glance

| Mode Badge | How to Enter | What It's For |
| :---: | :---: | :--- |
| **`NORMAL`** | Default / `Esc` | Navigate panes & grids, toggle steps/notes, adjust levels/pan, mute/solo, undo/redo, paste, open overlays. |
| **`INSERT`** | `i` | Rapid entry in **Channel Rack** (toggle step & advance right) or **Piano Roll** (place note & advance right by grid snap). |
| **`PLAY`** | `P` (`Shift+p`) | Turn your computer keyboard into a 2-octave chromatic piano for the focused channel. |
| **`VISUAL`** | `v` | Select a rectangular block of steps (Channel Rack) or notes (Piano Roll) to yank, delete, transpose, or quantize. |
| **`COMMAND`** | `:` | Type Ex commands (`:bpm 130`, `:w song.leeos`, `:plugin 1 Surge`, `:fx ins1 Reverb`, `:q`). |
| **`PALETTE`** | `/` | Fuzzy-search and run any **Action**, **Plugin**, **Parameter**, or **Sample** instantaneously. |

---

## Pane Switching (`Ctrl-w`) & `g` Prefix Shortcuts

### Switching Between Docked Panes (`Ctrl-w`)
Works in **`NORMAL`** and **`VISUAL`** modes (or click any pane with the mouse):

| Keys | Action |
| :--- | :--- |
| `Ctrl-w w` | Cycle forward through all visible panes (`Browser` -> `Channel Rack` -> `Piano Roll` -> `Mixer` -> wrap) |
| `Ctrl-w h` | Move focus left to the previous visible pane |
| `Ctrl-w l` | Move focus right to the next visible pane |
| `Ctrl-w j` | Focus **Piano Roll** (when visible) |
| `Ctrl-w k` | Focus **Channel Rack** |

### Global `g` Prefix & History Shortcuts (`NORMAL` Mode)

| Keys | Action |
| :--- | :--- |
| `gp` | Toggle and focus the **Piano Roll** pane for the active channel |
| `gb` | Toggle and focus the docked **Browser** pane |
| `go` | Open the pop-out native **Plugin Editor GUI** for the focused channel instrument or selected mixer FX slot |
| `u` | **Undo** last editing command (up to 128 history steps) |
| `Ctrl-r` | **Redo** undone command |
| `/` | Open the **`PALETTE`** (Fuzzy Search) overlay |

---

## Counted Motions & Actions

In **`NORMAL`** (and **`VISUAL`**) mode, type a number (`1`–`9999`) before a supported key to repeat it. Your pending count appears in the statusline as `count: N`.

Examples:
- `4l` — Move right 4 steps (or 4 grid snaps in Piano Roll)
- `12k` — Move up 12 semitones (1 octave) in Piano Roll
- `2j` — Move down 2 channels (or lower mixer fader by `1.0 dB`)
- `3p` — Paste your yanked pattern or Piano Roll notes 3 times in a row
- `6=` — Boost volume by `+3.0 dB` (`6 × 0.5 dB`)
- `4[` — Pan left by `-0.20` (`4 × 0.05`)
- `3>` — Extend note length by 3 grid snaps in Piano Roll

---

## `NORMAL` Mode Cheat Sheet

### Transport & Mode Entry
| Key | Action |
| :--- | :--- |
| `Space` | Play / Stop transport |
| `i` | Enter **`INSERT`** mode |
| `P` (`Shift+p`) | Enter **`PLAY`** mode |
| `v` | Enter **`VISUAL`** mode (anchors at current cursor) |
| `:` | Enter **`COMMAND`** mode |
| `/` | Enter **`PALETTE`** mode (Fuzzy Search) |

### Pane-Aware Navigation & Editing

| Key | **Channel Rack** | **Piano Roll** | **Mixer** | **Browser** | Count? |
| :--- | :--- | :--- | :--- | :--- | :---: |
| `h` / `l` | Move left / right across steps | Move left / right by grid snap (`240` ticks default) | Select previous / next strip (`M`, `1`..`16`) | *(no-op)* | Yes |
| `j` / `k` | Move down / up across channels | Move pitch **down** / **up** by 1 semitone | Nudge fader **down** (`-0.5 dB`) / **up** (`+0.5 dB`) | Move selection down / up | Yes |
| `Enter` | Toggle step at cursor | Insert / delete note at cursor | *(no-op)* | *(no-op)* | No |
| `x` | Clear step at cursor | Delete note at cursor | *(no-op)* | *(no-op)* | No |
| `p` | Paste yanked step block | Paste yanked Piano Roll notes | *(no-op)* | *(no-op)* | Yes |
| `S` (`Shift+s`) | *(no-op)* | Toggle FL-style **Slide** flag on note at cursor | *(no-op)* | *(no-op)* | No |
| `m` | Toggle **Mute** on channel | Toggle **Mute** on active channel | Toggle **Mute** on strip | *(no-op)* | No |
| `s` | Toggle **Solo** on channel | Toggle **Solo** on active channel | Toggle **Solo** on strip | *(no-op)* | No |
| `c` | Toggle **Cut Self** on channel | *(no-op)* | *(no-op)* | *(no-op)* | No |
| `-` / `=` (or `+`) | Nudge channel gain `±0.5 dB` | Nudge note velocity `±0.05` | Nudge strip fader `±0.5 dB` | *(no-op)* | Yes |
| `[` / `]` | Nudge channel pan `±0.05` | Nudge active channel pan `±0.05` | Nudge strip pan `±0.05` | *(no-op)* | Yes |
| `<` / `>` | Cycle target mixer insert (`M` ↔ `I1`..`I16`) | Shrink / extend note duration by 1 grid snap | *(no-op)* | *(no-op)* | Piano Roll only |

---

## `INSERT` Mode (Fast Step & Note Entry)

Press `i` from `NORMAL` mode to enter **`INSERT`** mode.

| Key | In **Channel Rack** | In **Piano Roll** |
| :--- | :--- | :--- |
| `Space` or `Enter` | Toggle step at cursor **and advance 1 step right** (wraps at pattern end) | Toggle note at cursor **and advance right 1 grid snap** (wraps at pattern end) |
| `h` / `l` | Move cursor left / right 1 step | Move cursor left / right 1 grid snap |
| `j` / `k` | Move cursor down / up 1 channel | Move pitch cursor down / up 1 semitone |
| `x` | Clear step at cursor (no advance) | Delete note at cursor (no advance) |
| `Esc` | Return to `NORMAL` mode | Return to `NORMAL` mode |

---

## `VISUAL` Mode (Block Copy, Clear, Transpose & Quantize)

Press `v` from `NORMAL` mode to drop an anchor at the current cursor position.

| Key | In **Channel Rack** | In **Piano Roll** |
| :--- | :--- | :--- |
| `[count]h` / `l` / `j` / `k` | Expand/shrink rectangular step selection | Expand/shrink time & pitch note selection |
| `y` | **Yank (copy)** selected steps -> `NORMAL` | **Yank (copy)** selected notes -> `NORMAL` |
| `d` or `x` | **Clear** all selected steps -> `NORMAL` | **Delete** all selected notes -> `NORMAL` |
| `K` / `J` (`Shift+k/j`) | *(no-op)* | **Transpose** selection `+1` / `-1` semitone -> `NORMAL` |
| `Ctrl-k` / `Ctrl-j` | *(no-op)* | **Transpose** selection `+12` / `-12` semitones (1 octave) -> `NORMAL` |
| `Q` (`Shift+q`) | *(no-op)* | **Quantize** selected notes to current grid snap -> `NORMAL` |
| `Space` | Play / Stop transport | Play / Stop transport |
| `Ctrl-w h/j/k/l/w` | Switch focused pane | Switch focused pane |
| `Esc` | Cancel selection -> `NORMAL` | Cancel selection -> `NORMAL` |

> **Tip:** In the Channel Rack, visual selections can span **multiple channels**! Select rows 1–3 across steps 1–8 (`v`, `2j`, `7l`, `y`), jump to step 9, and press `p` to duplicate your entire drum groove into the second half of the bar.

---

## `PLAY` Mode (2-Row QWERTY Piano)

Press **`P`** (`Shift+p`) from `NORMAL` mode to jam live on whichever channel your cursor is currently on (sampler or hosted instrument plugin). Holding a key sends Note On (velocity `1.0`); releasing it sends Note Off.

- **`Space`** still toggles Play/Stop so you can jam along with your beat.
- **`Esc`** sends All Notes Off and returns to `NORMAL` mode.

### Upper Row: `C5` (MIDI 72) to `C6` (MIDI 84)

```mermaid
flowchart LR
    subgraph UpperOctave["Upper Row — C5 (MIDI 72) to C6 (MIDI 84)"]
        direction LR
        q["q<br/>C5 (72)"]:::white --> k2["2<br/>C#5 (73)"]:::black --> w["w<br/>D5 (74)"]:::white --> k3["3<br/>D#5 (75)"]:::black --> e["e<br/>E5 (76)"]:::white --> r["r<br/>F5 (77)"]:::white --> k5["5<br/>F#5 (78)"]:::black --> t["t<br/>G5 (79)"]:::white --> k6["6<br/>G#5 (80)"]:::black --> y["y<br/>A5 (81)"]:::white --> k7["7<br/>A#5 (82)"]:::black --> u["u<br/>B5 (83)"]:::white --> i["i<br/>C6 (84)"]:::white
    end

    classDef white fill:#f6f8fa,stroke:#57606a,color:#24292f;
    classDef black fill:#24292f,stroke:#111111,color:#ffffff;
```

### Lower Row: `C4` (MIDI 60) to `C5` (MIDI 72)

```mermaid
flowchart LR
    subgraph LowerOctave["Lower Row — C4 (MIDI 60) to C5 (MIDI 72)"]
        direction LR
        z["z<br/>C4 (60)"]:::white --> s["s<br/>C#4 (61)"]:::black --> x["x<br/>D4 (62)"]:::white --> d["d<br/>D#4 (63)"]:::black --> c["c<br/>E4 (64)"]:::white --> v["v<br/>F4 (65)"]:::white --> g["g<br/>F#4 (66)"]:::black --> b["b<br/>G4 (67)"]:::white --> h["h<br/>G#4 (68)"]:::black --> n["n<br/>A4 (69)"]:::white --> j["j<br/>A#4 (70)"]:::black --> m["m<br/>B4 (71)"]:::white --> comma[",<br/>C5 (72)"]:::white
    end

    classDef white fill:#f6f8fa,stroke:#57606a,color:#24292f;
    classDef black fill:#24292f,stroke:#111111,color:#ffffff;
```

> **Note:** Hardware MIDI keyboards work at all times—even in `NORMAL`, `INSERT`, `VISUAL`, `COMMAND`, or `PALETTE` mode.

---

## `COMMAND` Mode (`:`) & `PALETTE` Mode (`/`)

### `COMMAND` Mode (Ex Command Bar)
Press `:` from `NORMAL` mode to type an Ex command in the statusline:
- **Printable keys:** Append characters
- **`Backspace`:** Delete last character
- **`Enter`:** Execute command and return to `NORMAL` (errors show in red in the statusline)
- **`Esc`:** Cancel and return to `NORMAL`

See every command in **[Ex Commands Reference](Ex-Commands-Reference.md)**.

### `PALETTE` Mode (Fuzzy Search Overlay)
Press `/` from `NORMAL` mode to fuzzy-search Actions, Plugins, Parameters, and Samples:
- **Printable keys:** Filter matches in real time
- **`Backspace`:** Delete last query character
- **`Enter`:** Execute the selected match and return to `NORMAL`
- **`Esc`:** Close overlay and return to `NORMAL`

---

**Navigation:** [Wiki Home](Home.md) | [Getting Started](Getting-Started.md) | [Piano Roll](Piano-Roll.md) | [Plugins & Workflow](Plugins-and-Workflow.md) | [Ex Commands Reference](Ex-Commands-Reference.md) | [Mixer & Signal Flow](Mixer-and-Signal-Flow.md)
