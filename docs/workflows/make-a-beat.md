---
title: Make a Beat
description: Load drum samples, program steps rapidly, duplicate bars, and keep 808s clean with Cut Self.
keywords: [beat, drums, kick, snare, hat, 808, load, sample, picker, pick, roots, audition, preview, paste, clipboard, step, insert, copy, yank, paste, duplicate, repeat, cutself, cut self, choke, add, rename, stepview, mini-preview, loop, steps, fill, fillsteps, preset, hihat]
---

# Make a Beat

Build drum patterns in the **Channel Rack** using samples, fast step entry, and block duplication.

## Quick Path

| Task                                        | Where                   | Keys / Command                                                                                     |
| :------------------------------------------ | :---------------------- | :------------------------------------------------------------------------------------------------- |
| Add / clone / move / delete channel         | Anywhere / Rack menu    | `:add [name]`, `:clonech [ch]`, `:movech <from> <to>`, `:delch [ch]`, or right-click channel label |
| Rename a channel                            | Channel Rack (`NORMAL`) | `R` or `:rename [ch] <name>`                                                                       |
| Pick a sample (fuzzy / tree, with audition) | Channel Rack (`NORMAL`) | `gf`, `:pick`, or `:load` (no path)                                                                |
| Load a sample by path                       | Anywhere (`COMMAND`)    | `:load <ch> <path>` (WAV, AIFF, FLAC, OGG); paste with `Ctrl-v`                                    |
| Use the OS file dialog                      | Anywhere                | `:load!` or `Ctrl-o` inside the picker                                                             |
| Drop audio onto a channel or new row        | Channel Rack (mouse)    | Drag from OS or Browser (`gb`) onto a row (replace) or below the last row (new channel)            |
| Toggle one step                             | Channel Rack (`NORMAL`) | `Enter` (or click step)                                                                            |
| Fill steps with a preset (FL-style)         | Channel Rack (`NORMAL`) | `F` (every 2), `3F` (every 3), right-click row, or `:fill [<ch>] <every> [<offset>] [add\|toggle]` |
| Rapid step entry                            | Channel Rack (`INSERT`) | `i`, then `Space` / `Enter`                                                                        |
| Set pattern length                          | Anywhere (`COMMAND`)    | `:steps <n>` (default `16`, integer `>= 1`)                                                        |
| Choke overlapping 808s                      | Channel Rack (`NORMAL`) | `c`, `C` button, or `:cutself <ch> on`                                                             |
| Transpose sampler channel pitch             | Anywhere (`COMMAND`)    | `:pitch [<ch>] <-48..48>` (semitones; undoable)                                                    |
| Toggle step grid / PR preview               | Channel Rack (`NORMAL`) | `gv` or `:stepview`                                                                                |

---

## Steps

### 1. Add channels & load samples
**Fastest: the Sample Picker.** Focus a channel and press **`gf`** (or run `:pick` / `:load`) to open the floating picker:
- **`Tab`** toggles **FUZZY** (type `snare tight`, all words must match) and **TREE** (`j`/`k`, `l`/`Enter` open, `h`/`-` parent, `/` filter).
- **`Ctrl-Space`** auditions the highlighted sample (in `TREE`, plain `Space` too); **`Ctrl-a`** toggles auto-audition.
- **`Enter`** loads into the focused channel and closes; **`Ctrl-Enter`** loads and stays open; **`Shift-Enter`** creates a new channel named after the file.
- **`Ctrl-0`..`Ctrl-9`** switch library root; **`Ctrl-b`** bookmarks the current folder (`:roots add <dir>` also works).
- **`Ctrl-o`** (or `:load!`) opens the native OS file dialog instead. **`Ctrl-v`** pastes a file or folder path to jump straight to it.
- **Drag-and-drop:** Drag supported audio files (`.wav`, `.aiff`, `.flac`, `.ogg`) from a GUI file manager or the docked Browser (`gb`) onto a Channel Rack row to replace its sample, or below the last row (`+ Drop to create new channel`) to append a new channel named from the file stem.

**By path:**
1. Press `:` to open the Command Bar (`Ctrl-v` pastes from the clipboard; `Ctrl-u` clears the line, `Ctrl-w` deletes a word).
2. Fresh desktop sessions open with an **empty Channel Rack** (`Empty Channel Rack — :add, gf, or drop audio files here`). Run `:add Kick` (or drop a sample onto the rack / press `gf`), then load samples into channels (`1`..`32`):
   ```text
   :add Kick
   :load 1 /path/to/kick.wav
   ```
   Wrap paths with spaces in `"double quotes"`. Adding an Audio clip to the Playlist also automatically creates a synced **`[AUDIO]`** row in the Channel Rack (1 row per unique audio source path) with `[AUDIO CLIP · M/I#]` badge rendering and bidirectional routing/gain/pan/mute/solo sync. Deleting an `[AUDIO]` channel removes its linked Playlist clip(s) undoably.
3. Need another channel? Run `:add Clap` (up to 32 channels).
4. Want to rename a channel you already added (like after loading Decent Sampler)? Focus it and press **`R`** (`Shift+r`) to prefill `:rename <ch> `, or run `:rename 5 "Decent Sampler"`.

### 2. Program a basic groove (`NORMAL` mode)
- Move with `h` / `l` (steps) and `j` / `k` (channels). Use counts like `4l` to jump 4 steps (1 beat).
- Press **`Enter`** to toggle the step under the cursor (or click it directly).
- **Fast preset (FL-style fill):** focus a free-hat channel and press **`F`** — hits land on every 2 steps (classic 8th-note hats), replacing that channel's pattern. Use a count for other feels (`3F` triplet steps, `4F` quarter notes), add an offset with `:fill <ch> 2 1 add` for offbeats, **right-click** the channel row for the FL-exact menu (**Fill each 2 / 4 / 8 steps**), or pick **Fill every 2 / 4 / 8 steps** / **Clear Channel Steps** in the `/` palette. Press **`u`** to undo a fill.

### 3. Rapid-fire entry (`INSERT` mode)
1. Press **`i`** in the Channel Rack.
2. Press **`Space`** or **`Enter`** to toggle the step **and automatically advance 1 step right** (wraps at pattern end).
3. Press **`x`** to clear without advancing, or `h`/`j`/`k`/`l` to reposition.
4. Press **`Esc`** when done.

### 4. Highlight, copy & repeat bars (`VISUAL` mode)
1. Place the cursor on Step 1 and press **`v`**.
2. Expand the highlight with `[count]h/l/j/k` (e.g., `3l` for Steps 1–4; `0`/`^` to start, `$` to end).
3. Press **`y`** to yank (copy) and return to `NORMAL`.
4. Move to the target step (e.g., `4l`) and press **`3p`** to paste 3 copies back-to-back.
- To clear a highlighted block instead, press **`d`** or **`x`**.

### 5. Keep 808s & hi-hats tight (`Cut Self`)
Channel 4 (`808`) starts with **Cut Self** on so each new hit chokes the previous tail.
- Focus any channel and press **`c`**, click **`C`** on the row, or run `:cutself <ch> on|off|toggle`.

---

## Tips
- **Fill presets:** `F` (every 2 steps) is the fastest closed-hat pattern; `3F` gives triplet steps, `:fill <ch> 4 2` starts on step 3, `add` keeps your existing hits, and `:fill <ch> clear` empties a channel. In `VISUAL`, `F` fills just the highlighted range.
- **Change pattern length:** `:steps 32` for 2 bars, `:steps 64` for 4 bars, `:steps 128` for 8 bars, `:steps 12` for triplet/3-beat feels.
- **Change tempo:** `:bpm 140` or click/drag **BPM** in the Transport Bar.
- **Sampler pitch transpose:** `:pitch 4 -2` lowers Channel 4's sampler playback by 2 semitones (`-48..+48`, undoable, persisted in `.leeos`; plugin channels are unaffected).
- **Unified Piano Roll & mini-preview:** Channel Rack steps are stored directly inside `PianoRollClip` as real `C4` (`60`) one-shot notes (`isStepOneShot = true`, emitting `NoteOn` only so drums/808s ring out with zero double-triggering). Plain step hits keep the 16-step button grid; pitching, resizing, or adding slides auto-switches the row to the Piano Roll mini-preview. Clear a channel cleanly with `:clearpr`, `:fill clear`, `/` → **Clear Piano Roll**, or right-click → **Clear Piano Roll (:clearpr)**. Press **`Enter`** on a mini-preview row to open the Piano Roll, or **`gv`** (`:stepview`) to toggle raw step buttons.

## Related
- [Write Melodies & Slides](write-melodies-and-slides.md)
- [Arrange a Song](arrange-a-song.md)
- [Mix, Route & Sidechain](mix-and-route.md)
- [Ex Commands Reference](../wiki/Ex-Commands-Reference.md)
