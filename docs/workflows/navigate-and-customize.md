---
title: Navigate & Manage Workspace
description: Master the 6 modes, pause vs stop transport, jump to start/end, exit or resize panes, use the Fuzzy Palette and Browser, undo/redo, save/load, and play live with QWERTY/MIDI.
keywords: [navigate, mode, esc, cancel, stuck note, pause, stop, play, rewind, space, ctrl+space, jump, beginning, start, end, 0, ^, $, count, exit pane, close pane, hide pane, switch pane, focus, resize pane, split, ctrl-w, palette, fuzzy, search, browser, rename, undo, redo, save, open, project, leeos, quit, qwerty, midi, play mode]
---

# Navigate & Manage Workspace

Essential everyday controls for moving around LeeOsDAW, controlling playback, managing panes, and saving your work.

## Quick Path

| Goal | Keys / Command |
| :--- | :--- |
| Return to `NORMAL` / stop stuck notes | `Esc` |
| Play / **Stop & rewind** to `1:1:1` | `Space` |
| Play / **Pause in place** (resume from playhead) | `Ctrl+Space` |
| Jump to **beginning** / **end** of row, timeline, strip, or list | `0` or `^` / `$` |
| Move or act by N units (Vim counts) | `[1..9999]` before `h/j/k/l`, `p`, `<`, `>`, `-`, `=`, `[`, `]` |
| Switch pane focus (`NORMAL` / `VISUAL`) | `Ctrl-w w` (cycle), `h` / `l` (left/right), `j` (PR), `k` (Rack) |
| **Hide / reopen** toggleable panes | `gp` (Piano Roll), `ga` (Playlist), `gb` (Browser) |
| **Resize** focused pane | `Ctrl-w <` / `>` (width), `Ctrl-w -` / `+` (height), `Ctrl-w =` (equalize) |
| Fuzzy-search actions, plugins, params, samples | `/` (`PALETTE` mode) |
| Rename focused channel | `R` (`Shift+r`) or `:rename [ch] <name>` |
| Undo / Redo (128 steps) | `u` / `Ctrl-r` |
| Save / Open `.leeos` project | `:w [path]` / `:e <path>` |
| Quit | `:q` / `:quit` |

---

## Key Everyday Concepts

### Pause vs. Stop (`Ctrl+Space` vs. `Space`)
- **`Space`** — Plays, or **stops and rewinds** to `1:1:1` (FL Studio behavior; sends All Notes Off).
- **`Ctrl+Space`** — Plays, or **pauses in place** so pressing it again resumes from the exact tick (sends All Notes Off).

### Exiting vs. Hiding a Pane
- **Leave focus (keep pane visible):** Press `Ctrl-w w` (cycle), `Ctrl-w h` / `l` (previous/next visible pane), `Ctrl-w k` (Channel Rack), or `Ctrl-w j` (Piano Roll). Or just click another pane.
- **Hide/close a toggleable pane:** Press **`gp`** (`:pr`), **`ga`** (`:playlist`), or **`gb`** (`:browser`) to toggle it shut.

### Resizing Panes
- **Width:** `Ctrl-w <` (narrow) / `Ctrl-w >` (widen), or drag the splitter with the mouse.
- **Height (center stack):** `Ctrl-w -` (shrink) / `Ctrl-w +` (grow).
- **Reset all splits:** `Ctrl-w =`.

### Jumping to Start / End & Counts
- **`0` or `^`** jumps to the start (`0` appends to an active count like `10`; `^` always jumps to start).
- **`$`** jumps to the end.
- Both also **extend selections** in `VISUAL` mode.
- **Counts:** Type a number before any supported motion or action (`4l`, `12k`, `3p`, `6=`, `4[`, `3>`).

### Fuzzy Palette (`/`) & Browser (`gb`)
- Press **`/`** in `NORMAL` mode to search across **Actions**, **Plugins**, **Parameters**, and **Samples**. Press `Enter` to run, `Esc` to close.
- Press **`gb`** (or `:browser "/path/to/samples"`) to dock/hide the sample & plugin Browser. Use `j`/`k` to move.

### Play Live: QWERTY & Hardware MIDI
- **Hardware MIDI keyboards** work immediately in *every* mode.
- **QWERTY piano:** Focus any channel and press **`P`** (`Shift+p`) to enter `PLAY` mode:
  - Lower row `z`–`,` plays `C4`–`C5`; upper row `q`–`i` plays `C5`–`C6`.
  - `Space` still toggles Play/Stop; `Esc` sends All Notes Off and returns to `NORMAL`.

### Save, Load & Undo
- **`u` / `Ctrl-r`** undoes/redoes up to 128 musical or mixing edits without glitching playback.
- **`:w song.leeos`** saves the full session (patterns, notes, Playlist clips, STFT Stretch, mixer routing, sends/sidechain, plugin states) to `.leeos` JSON v2. Quick-save anytime with `:w`.
- **`:e song.leeos`** loads v2 (and automatically migrates legacy v1 projects).

## Related
- [Make a Beat](make-a-beat.md)
- [Write Melodies & Slides](write-melodies-and-slides.md)
- [Modes & Keybindings Deep Reference](../wiki/Modes-and-Keybindings.md)
- [Ex Commands Reference](../wiki/Ex-Commands-Reference.md)
