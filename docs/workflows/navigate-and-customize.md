---
title: Navigate & Manage Workspace
description: Master the 7 modes, pause vs stop transport, jump to start/end, exit or resize panes, use the Fuzzy Palette and Browser, undo/redo, save/load, and play live with QWERTY/MIDI.
keywords: [navigate, picker, gf, roots, clipboard, paste, ctrl-v, mode, esc, cancel, stuck note, pause, stop, play, rewind, space, ctrl+space, jump, beginning, start, end, 0, ^, $, count, exit pane, close pane, hide pane, switch pane, focus, resize pane, split, ctrl-w, palette, fuzzy, search, browser, rename, undo, redo, save, autosave, recover, backup, open, project, leeos, quit, qwerty, midi, play mode, fill, preset, hihat]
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
| Move or act by N units (Vim counts) | `[1..9999]` before `h/j/k/l`, `p`, `<`, `>`, `-`, `=`, `[`, `]`, `F` |
| Switch pane focus (`NORMAL` / `VISUAL`) | `Ctrl-w w` (cycle), `h` / `l` (left/right), `j` (PR), `k` (Rack) |
| **Hide / reopen** toggleable panes | `gp` (Piano Roll), `ga` (Playlist), `gb` (Browser) |
| **Resize** focused pane | `Ctrl-w <` / `>` (width), `Ctrl-w -` / `+` (height), `Ctrl-w =` (equalize) |
| Fuzzy-search actions, plugins, params, samples | `/` (`PALETTE` mode) |
| Fill focused channel steps with a preset (FL-style) | `F` = every 2 steps, `<count>F` = every `<count>` steps (`NORMAL` Channel Rack, `VISUAL` range fill), `gF`, or `:fill [<ch>] <every> [offset] [add\|toggle]` |
| Open the floating Sample Picker | `gf`, `:pick`, or `:load` (`PICKER` mode) |
| Open the in-DAW help overlay | `F1`, `?` (NORMAL), or `:help [page]` (`HELP` mode) |
| Paste from the clipboard into a prompt | `Ctrl-v` / `Ctrl-Shift-v` / `Shift-Insert` (`COMMAND`, `PALETTE`, `PICKER`) |
| Clear / delete word in a prompt | `Ctrl-u` / `Ctrl-w` |
| Manage sample library roots | `:roots`, `:roots add <dir>`, `:roots rm <n>` |
| Rename focused channel | `R` (`Shift+r`) or `:rename [ch] <name>` |
| Undo / Redo (128 steps) | `u` / `Ctrl-r` |
| Browse CommandBar history | `Up` / `Down` inside `COMMAND` (`:`) mode (64 entries, preserves draft) |
| Save / Open `.leeos` project | `:w [path]` (`:w` untitled or `:w!` opens OS Save dialog) / `:e [path]` (`:e` or `:e!` opens OS Open dialog) |
| Quit (guards unsaved `*` changes) | `:q` / `:quit` (modal: `s` Save & Quit, `d` Discard & Quit, `c`/`Esc` Cancel), `:q!` (force quit), `:wq` (save & quit) |

Help pages render their embedded Markdown as native documentation: headings, nested lists, bold keyboard names, and shortcut tables use distinct styling, while long text wraps to the modal width. Scroll motions traverse rendered rows so wrapped paragraphs and list items remain reachable.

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
- Press **`gb`** (or `:browser "/path/to/samples"`) to dock/hide the sample & plugin Browser. Single-click or press `Space` on an audio file to **audition** without overwriting the active channel; double-click or press `Enter` to load/enter directories; `l` descends directories, `h`/`-`/`Backspace` ascends, and mouse wheel scrolls vertically. Drag audio items directly onto the **Channel Rack** or **Playlist**.

### Sample Picker (`gf`) & Clipboard
- Press **`gf`** to open the floating **Sample Picker** (`PICKER` mode). It is context-aware: it targets the focused **Channel Rack** channel by default, or the focused **Playlist** track & bar (`Master` routing) when the Playlist is focused (`Enter` / `Ctrl-Enter` / `Shift-Enter` drop Audio clips; `Ctrl-o` opens the native OS file dialog). `Tab` switches **FUZZY** / **TREE**; `Ctrl-Space` auditions; `Esc` closes. Unicode filenames (for example, `café.wav`) and UI punctuation render as intended. Details in [Make a Beat](make-a-beat.md) and [Arrange a Song](arrange-a-song.md).
- Library roots persist across sessions. Add one with **`Ctrl-b`** in `TREE` mode or `:roots add <dir>`; the Browser pane (`gb`) shows them too.
- **`Ctrl-v`** pastes clipboard text into `COMMAND`, `PALETTE`, and `PICKER` prompts. `file://` links are decoded and spaced paths are auto-quoted in the Command Bar.

### Play Live: QWERTY Piano, Scale Lock & Live MIDI Recording
- **Hardware MIDI keyboards** work immediately in *every* mode.
- **Plugin-aligned QWERTY piano:** Focus any channel and press **`Ctrl-t`** (or **`P`** / `:qwerty`) to toggle `PLAY` mode:
  - If a plugin editor has keyboard focus, click a main-window pane first; the editor remains open and mapped PLAY keys then reach the selected channel's instrument.
  - White keys `a s d f g h j k l ;` and black keys `w e t y u o p` play `C4`–`E5` (matching Chopper and Drummer).
  - Shift octave with **`z` / `x`** (in Chromatic mode) or **`[` / `]`** (`Left` / `Right` in all modes); adjust velocity with **`-` / `=`** (or `Down` / `Up`).
  - Cycle **Scale Lock** presets (`Chromatic`, `Major`, `Minor`, `Harmonic Minor`, `Pentatonic Major/Minor`, `Blues`, `Dorian`, `Mixolydian`) with **`Tab`** and root note with **`Shift+Tab`** (or `:qwerty scale <name>` / `:qwerty root <C..B>` / `/` Palette).
  - Press **`Ctrl-r`** (or `:midirec`) to arm **Live MIDI Recording** and hit **`Space`** to record played notes straight into the active channel's Piano Roll (quantized to Piano Roll snap, undoable with `u`). Pressed keys light up live on the Piano Roll keyboard strip.
  - With count-in enabled, live notes remain audible during pre-roll, but `:midirec` excludes them from the take until the transport downbeat.
  - **2D Pointer Expression (`Ctrl-e` / `Ctrl-l`):** Inside `PLAY` mode, press **`Ctrl-e`** to toggle relative pointer expression capture (Y = Volume, X = Axis B, diagonal = emergent Axis C). Press **`Ctrl-l`** to toggle `SPRING` (return to neutral on release) vs. `LATCH` (hold last position). A compact HUD shows the `(X, Y)` crosshair and live readouts. *Known OS limitation:* laptop palm rejection ("Disable touchpad while typing") may suppress trackpad motion for ~200–500 ms after keypresses; external mice are unaffected.
  - **`Esc`** or **`Ctrl-t`** exits `PLAY` mode, releases pointer capture, sends All Notes Off, and finalizes any held recorded notes.

### Save, Load & Undo
- **`u` / `Ctrl-r`** undoes/redoes up to 128 musical or mixing edits without glitching playback.
- **`:w song.leeos`** saves the full session (patterns, notes, Playlist clips, STFT Stretch, mixer routing, sends/sidechain, plugin states) to `.leeos` JSON v2. Quick-save anytime with `:w`; on an untitled project (or with `:w!`), LeeOsDAW opens the native OS Save dialog.
- **`:e song.leeos`** loads v2 (and automatically migrates legacy v1 projects); running `:e` (with no path) or `:e!` opens the native OS Open dialog.
- **Periodic phantom auto-save (`:autosave`):** Enabled by default every `60s` with a rolling cap of `10` snapshots stored in `<configDir>/autosaves/` (settings persisted in `<configDir>/autosave.json`). Auto-save never overwrites your active `.leeos` file, covers untitled projects, skips writes when nothing changed, and defers during active recording or export. Use `:autosave off` / `:autosave on` / `:autosave interval <sec>` (5–3600) to configure, and `:autosave list` / `:autosave recover [index]` (or `:e <path>`) to restore with no startup popup. Recovering clears the active project path so `:w` prompts Save As.
- **Command history:** Press **`Up` / `Down`** inside the `:` Command Bar to recall up to 64 prior commands while preserving your current draft.

## Related
- [Make a Beat](make-a-beat.md)
- [Write Melodies & Slides](write-melodies-and-slides.md)
- [Modes & Keybindings Deep Reference](../wiki/Modes-and-Keybindings.md)
- [Ex Commands Reference](../wiki/Ex-Commands-Reference.md)

## Manage Directories with the Paths Manager & Unified Directory Picker

1. Open the Paths Manager via `:paths`, the `/` Fuzzy Palette (`Manage Directories & Plugin Paths (:paths)`), or the `Paths` button in the docked `BrowserPane` header.
2. Switch tabs with `Tab` / `Shift+Tab` / `1` / `2` / `3`:
   - **`[1] Plugin Paths`**: `Space` toggles enabled state, `a` adds via the Unified Directory Picker, `d`/`x` removes custom paths, `s`/`Enter` scans all enabled paths, `S` scans the highlighted path, `B` views/clears quarantined plugins.
   - **`[2] Sample Roots`**: `a` adds a root, `d`/`x` removes it, `r` re-indexes, `Enter` opens it in Browser.
   - **`[3] Recordings & Export`**: `a`/`Enter` sets a custom directory, `d`/`x`/`Backspace` resets to default.
3. In the Unified Directory Picker, use `j`/`k`/`h`/`l` to browse, `/` to filter, `Ctrl-d`/`Ctrl-u` for half-page scrolling in both Fuzzy and Tree modes (`Ctrl-x` clears the query), `Enter` on `./` (or `Space` / `Ctrl-Enter` on any row) to confirm, or `Ctrl-o` for the native OS folder dialog.

## Universal Zoom, Mid-Tier Jumps & Snap Re-Snapping

- **Zoom**: `zi`/`zo`/`z0`/`zf`/`zz` (pending `z` shows in statusline `showcmd`) or `Ctrl-=`/`Ctrl--`/`Ctrl-0` on Playlist and Piano Roll.
- **Coarse jumps**: `H`/`L` jump `±1 bar` (Playlist), `±1 beat` (Piano Roll), `±16 steps` (Channel Rack); `Ctrl-d`/`Ctrl-u` jump `±1 octave` (Piano Roll), half-page (Browser, Channel Rack, Sample Picker), or `±6 dB` (Mixer).
- **Smooth speed multiplier**: press `f` in `NORMAL`/`VISUAL`/`GRAB` to cycle `1x` -> `4x` -> `8x` -> `12x` -> `24x` -> `1x` (shows `SPD 4x` / `SPD 8x` / `SPD 12x` / `SPD 24x` in Statusline), or hold `Alt+h/j/k/l` for momentary `>= 4x` precision scaling (Playlist/PR `h`/`l`, Mixer `j`/`k`, `PlaylistGrab` moves).
- **Selector Window (`/`, `a`)**: use `Tab` to cycle filter tabs (`All` / `Effects` / `Instruments` / `Actions`), `Ctrl-j`/`Ctrl-k`/`Ctrl-n`/`Ctrl-p`/`Up`/`Down` to move, `Ctrl-d`/`Ctrl-u` or mouse wheel to scroll, and read right-aligned shortcut/format pills plus inline keybind hints in Mixer, Channel Rack, Transport Bar, and Playlist context menus.
- **Window-aware playback**: starting playback from stopped automatically enters `SONG` mode when focused on Playlist and `PAT` mode on Channel Rack / Piano Roll (preserving playhead position after `S` slice).
- **Visual `g`-prefix**: `gs` cycles grid snap and `gg` jumps to top while staying in Visual mode.
- **Snap re-snapping**: changing snap via `gs` or `:snap` to any non-`none` division snaps the active cursor to the nearest grid line; switching to `none` keeps the exact tick.
