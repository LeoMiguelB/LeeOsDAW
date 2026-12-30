---
title: Write Melodies & Slides
description: Open the 960 PPQN Piano Roll, change grid snap, resize or prolong groups of notes, transpose, quantize, and add FL-style Slide glides.
keywords: [piano roll, pr, gp, open piano roll, exit piano roll, clearpr, step-notes, ghost, ghost notes, velocity lane, stalk, melody, chord, notes, length, duration, prolong, shorten, resize, highlight, visual, copy, paste, drag and copy, transpose, octave, semitone, quantize, snap, grid, triplet, 1/8, 1/2, bar, velocity, slide, glide, portamento, 808]
---

# Write Melodies & Slides

Use the **960 PPQN Piano Roll** for chords, melodies, hi-hat rolls, and gliding 808 basslines. Every channel has its own Piano Roll clip inside each Pattern.

## Quick Path

| Task | Where | Keys / Command |
| :--- | :--- | :--- |
| Open / hide Piano Roll | Anywhere (`NORMAL`) | `gp` or `:pr` |
| Leave focus without hiding | Piano Roll (`NORMAL` / `VISUAL`) | `Ctrl-w k` (Rack) or `Ctrl-w w` |
| Change grid snap | Piano Roll (`NORMAL`) | `gs` (cycle) or `:snap pr <val>` |
| Add / remove / audition note | Piano Roll (`NORMAL` / mouse) | `Enter` / click (`x` overlap-deletes; right-click deletes; key-strip clicks audition) |
| Move / resize note by mouse | Piano Roll (mouse) | Drag note body to move; drag right edge (`6 px`) to resize |
| Scroll / zoom & seek | Piano Roll (mouse / keys) | `Wheel` pitch, `Shift+Wheel` time, `Ctrl+Wheel` zoom; click ruler or `g<Space>` to seek |
| Switch channel | Piano Roll (`NORMAL`) | `]c` / `[c` |
| Rapid note entry | Piano Roll (`INSERT`) | `i`, then `Space` / `Enter` |
| Shorten / prolong a note | Piano Roll (`NORMAL`) | `[count]<` / `[count]>` |
| Prolong a group of notes | Piano Roll (`VISUAL`) | `v`, select, `[count]<` / `[count]>` |
| Transpose selected notes | Piano Roll (`VISUAL` / `NORMAL`) | `[count]K`/`J` (`±count`), `Ctrl-k`/`Ctrl-j` (`±12`; stays in `VISUAL`) |
| Nudge / drag velocity | Piano Roll (`NORMAL` / `VISUAL` / mouse) | `[count]-` / `[count]=` (`±0.05 * count`; stays in `VISUAL`), or drag stalks in bottom Velocity Lane |
| Toggle Ghost Notes | Piano Roll (`NORMAL` / `COMMAND`) | `gG` or `:ghost [on\|off\|toggle]` (shows other channels' notes behind active channel; on by default) |
| Quantize selected notes | Piano Roll (`VISUAL`) | `Q` (`Shift+q`) |
| Toggle FL-style Slide | Piano Roll (`NORMAL`) | `S` (`Shift+s`) |
| Clear all notes & steps on channel | Anywhere (`COMMAND`) / `/` / Rack menu | `:clearpr [<ch>]`, `:fill [<ch>] clear`, or `/` → **Clear Piano Roll** (undoable) |

---

## Steps

### 1. Open the Piano Roll & set your grid snap
1. Focus the channel you want to write on (e.g., `808` or a synth).
2. Press **`gp`** (or run `:pr`) to open and focus the Piano Roll.
3. Set the grid snap to match what you're writing:
   - Press **`gs`** to cycle (`bar`, `1/2`, `1/4`, `1/8`, `1/16`, `1/32`, `1/3`, `1/6`, `none`).
   - Or jump directly with `:snap pr 1/8`, `:snap pr 1/3` (triplets), or `:snap none`.

> **Unified Single Source of Truth (FL Studio Architecture):** Channel Rack steps are stored directly inside `PianoRollClip` as real `C4` (`60`) `isStepOneShot` notes (`NoteOn` only, zero double-triggering). Every step hit is a first-class note in the Piano Roll — draggable, transposable, resizable (resizing clears `isStepOneShot` for standard `NoteOn` + `NoteOff`), and deletable via `x`, `v`+`d`, or `:clearpr [<ch>]`. Clear all notes and step hits from `:clearpr`, `:fill clear`, `/` → **Clear Piano Roll**, or the Channel Rack right-click menu.

### 2. Place notes & chords
- Move with **`h`/`l`** (time by grid snap) and **`j`/`k`** (pitch by 1 semitone). Prefix counts like `4l` (1 beat at `1/16` snap) or `12k` (1 octave).
- Jump to pattern start with **`0`** or **`^`**, and to the end with **`$`**.
- Press **`Enter`** to toggle a note at the cursor (default length `240` ticks / `1/16`).
- Press **`3>`** right after placing a note to prolong it by 3 grid snaps (`<` shortens).
- **Chords:** Place notes on the same tick at different pitches (e.g., `Enter`, `3k`, `Enter`, `4k`, `Enter` for a minor triad).
- **Rapid entry:** Press **`i`** for `INSERT` mode — `Space`/`Enter` toggles a note and advances right by 1 snap.

### 3. Highlight, copy, prolong, transpose & quantize (`VISUAL` mode)
Think of this as your keyboard replacement for FL Studio's box-select + drag:
1. Move to a corner of the notes and press **`v`**.
2. Expand the selection with `[count]h/l/j/k` (or `0`/`^`/`$`).
3. Choose an action:
   - **Prolong / shorten all highlighted notes:** `[count]>` / `[count]<` (stays in `VISUAL` so you can tweak repeatedly; undoable).
   - **Copy & paste:** `y` to yank -> move to destination -> `p` (or `3p` to repeat 3 times).
   - **Delete:** `d` or `x`.
   - **Transpose:** `K` / `J` (`+1` / `-1` semitone) or `Ctrl-k` / `Ctrl-j` (`+12` / `-12` semitones / 1 octave).
   - **Quantize to current snap:** `Q` (`Shift+q`).

### 4. Write an FL-style 808 Slide
1. Place a sustained base note (e.g., `C4`, then `3>` to hold it for 1 beat).
2. Move ahead while it's still holding (e.g., `2l`), move up to the target pitch (e.g., `12k` for `C5`), and press **`Enter`**.
3. Press **`S`** (`Shift+s`) on that second note to mark it as **Slide**.
- The playing voice glides smoothly in pitch over the Slide note's duration **without retriggering the attack**.
- Shorter Slide note = faster snap; longer Slide note = slower bend.

---

## Tips
- **Ghost Notes & Velocity Lane:** Other channels' notes in the active pattern appear faintly behind your active channel (`gG` / `:ghost` toggles them). Drag vertical stalks in the bottom 44 px **Velocity Lane** (coalesced to one undo step) to sculpt dynamics with the mouse.
- **Undo anything:** `u` / `Ctrl-r` covers every Piano Roll edit (including bulk resize, transpose, quantize, and velocity lane drags).
- **Mute/Solo while editing:** `m` / `s` and `[[` / `]]` (pan) control the active channel without leaving the Piano Roll.

## Related
- [Make a Beat](make-a-beat.md)
- [Arrange a Song](arrange-a-song.md)
- [Piano Roll Deep Reference](../wiki/Piano-Roll.md)
