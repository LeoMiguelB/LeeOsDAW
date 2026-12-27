# Modes & Keybindings

LeeOsDAW uses a clean, 5-mode Vim-inspired keyboard system. Look at the colored badge in the bottom-left corner of the **Statusline** to see which mode you're in at any time.

---

## The Golden Rule: `Esc` Is Your Safety Net

Pressing **`Esc`** from *any* mode always:
1. Returns you immediately to **`NORMAL`** mode.
2. Cancels any half-typed count, `Ctrl-w` prefix, visual selection, or `:` command.
3. Sends **All Notes Off** if you were in `PLAY` mode so a note never gets stuck.

---

## The 5 Modes at a Glance

| Mode Badge | How to Enter | What It's For |
| :---: | :---: | :--- |
| **`NORMAL`** | Default / `Esc` | Navigate grids, toggle steps, adjust levels/pan, mute/solo, paste patterns, switch panes. |
| **`INSERT`** | `i` | Fast step-by-step drum programming (`Space`/`Enter` toggles and auto-advances right). |
| **`PLAY`** | `P` (`Shift+p`) | Turn your computer keyboard into a 2-octave chromatic piano for the armed channel. |
| **`VISUAL`** | `v` | Select a rectangular block of steps (single or multi-channel) to yank (`y`) or clear (`d`/`x`). |
| **`COMMAND`** | `:` | Type Ex commands (`:bpm 130`, `:load 1 kick.wav`, `:route ins1 ins5`, `:q`). |

---

## Pane Switching (`Ctrl-w`)

Works in **`NORMAL`** and **`VISUAL`** modes (or just click either pane with the mouse):

| Keys | Action |
| :--- | :--- |
| `Ctrl-w h` | Focus **Channel Rack** (left pane) |
| `Ctrl-w l` | Focus **Mixer** (right pane) |
| `Ctrl-w w` | Toggle focus between **Channel Rack** and **Mixer** |

---

## Counted Motions & Actions

In **`NORMAL`** (and **`VISUAL`**) mode, type a number (`1`–`9999`) before a supported key to repeat it. Your pending count appears in the statusline as `count: N`.

Examples:
- `4l` — Move right 4 steps (one full beat)
- `2j` — Move down 2 channels (or lower mixer fader by `1.0 dB`)
- `3p` — Paste your yanked pattern 3 times in a row
- `6=` — Boost volume by `+3.0 dB` (`6 × 0.5 dB`)
- `4[` — Pan left by `-0.20` (`4 × 0.05`)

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

### Navigation & Editing (Pane-Aware)
| Key | In **Channel Rack** | In **Mixer** | Supports Count? |
| :--- | :--- | :--- | :---: |
| `h` / `l` | Move cursor left / right across steps | Select previous / next strip (`M`, `1`..`16`) | Yes |
| `j` / `k` | Move cursor down / up across channels | Nudge strip fader **down** (`-0.5 dB`) / **up** (`+0.5 dB`) | Yes |
| `Enter` | Toggle step at cursor | *(no-op)* | No |
| `x` | Clear step at cursor | *(no-op)* | No |
| `p` | Paste yanked block starting at cursor | *(no-op)* | Yes (`3p`) |
| `m` | Toggle **Mute** on current channel | Toggle **Mute** on selected strip | No |
| `s` | Toggle **Solo** on current channel | Toggle **Solo** on selected strip | No |
| `c` | Toggle **Cut Self** on current channel | *(no-op)* | No |
| `-` / `=` (or `+`) | Nudge channel gain `-0.5 dB` / `+0.5 dB` | Nudge strip fader `-0.5 dB` / `+0.5 dB` | Yes |
| `[` / `]` | Nudge channel pan `-0.05` (L) / `+0.05` (R) | Nudge strip pan `-0.05` (L) / `+0.05` (R) | Yes |
| `<` / `>` | Cycle channel's target mixer insert (`M` ↔ `I1`..`I16`) | *(no-op)* | No |

---

## `INSERT` Mode (Fast Step Entry)

Press `i` from `NORMAL` mode to enter **`INSERT`** mode.

| Key | Action |
| :--- | :--- |
| `Space` or `Enter` | Toggle step at cursor **and advance 1 step right** (wraps around at pattern end) |
| `h` / `j` / `k` / `l` | Move cursor left / down / up / right without leaving Insert mode |
| `x` | Clear step at cursor (does not advance) |
| `Esc` | Return to `NORMAL` mode |

---

## `VISUAL` Mode (Block Copy & Clear)

Press `v` from `NORMAL` mode to drop an anchor at the current channel and step.

| Key | Action |
| :--- | :--- |
| `h` / `j` / `k` / `l` | Expand/shrink rectangular selection (supports counts like `3l`, `2j`) |
| `y` | **Yank (copy)** the selected rectangle to the clipboard and return to `NORMAL` |
| `d` or `x` | **Delete (clear)** all steps inside the selected rectangle and return to `NORMAL` |
| `Space` | Play / Stop transport |
| `Ctrl-w h/l/w` | Switch focused pane |
| `Esc` | Cancel selection and return to `NORMAL` |

> **Tip:** Visual selections can span **multiple channels**! Select rows 1–3 across steps 1–8 (`v`, `2j`, `7l`, `y`), jump to step 9, and press `p` to duplicate your entire drum groove into the second half of the bar.

---

## `PLAY` Mode (2-Row QWERTY Piano)

Press **`P`** (`Shift+p`) from `NORMAL` mode to jam live on whichever channel your cursor is currently on. Holding a key sends Note On (velocity `1.0`); releasing it sends Note Off.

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

> **Note:** Hardware MIDI keyboards work at all times—even in `NORMAL`, `INSERT`, `VISUAL`, or `COMMAND` mode.

---

## `COMMAND` Mode (Ex Command Bar)

Press `:` from `NORMAL` mode to focus the Ex command bar in the statusline.

| Key | Action |
| :--- | :--- |
| Printable keys | Append characters to the command |
| `Backspace` | Delete last character |
| `Enter` | Execute command and return to `NORMAL` (errors appear in red in the statusline) |
| `Esc` | Cancel command and return to `NORMAL` |

See the full list of commands in **[Ex Commands Reference](Ex-Commands-Reference.md)**.

---

**Navigation:** [Wiki Home](Home.md) | [Getting Started](Getting-Started.md) | [Ex Commands Reference](Ex-Commands-Reference.md) | [Mixer & Signal Flow](Mixer-and-Signal-Flow.md)
