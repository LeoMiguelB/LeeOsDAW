---
title: Make a Beat
description: Load drum samples, program steps rapidly, duplicate bars, and keep 808s clean with Cut Self.
keywords: [beat, drums, kick, snare, hat, 808, load, sample, step, insert, copy, yank, paste, duplicate, repeat, cutself, cut self, choke, add, rename, stepview, mini-preview, loop, steps]
---

# Make a Beat

Build drum patterns in the **Channel Rack** using samples, fast step entry, and block duplication.

## Quick Path

| Task | Where | Keys / Command |
| :--- | :--- | :--- |
| Add a channel | Anywhere (`COMMAND`) | `:add [name]` |
| Rename a channel | Channel Rack (`NORMAL`) | `R` or `:rename [ch] <name>` |
| Load a sample | Anywhere (`COMMAND`) | `:load <ch> <path>` (WAV, AIFF, FLAC, OGG) |
| Toggle one step | Channel Rack (`NORMAL`) | `Enter` (or click step) |
| Rapid step entry | Channel Rack (`INSERT`) | `i`, then `Space` / `Enter` |
| Set pattern length | Anywhere (`COMMAND`) | `:steps <1..64>` (default `16`) |
| Choke overlapping 808s | Channel Rack (`NORMAL`) | `c`, `C` button, or `:cutself <ch> on` |
| Toggle step grid / PR preview | Channel Rack (`NORMAL`) | `gv` or `:stepview` |

---

## Steps

### 1. Add channels & load samples
1. Press `:` to open the Command Bar.
2. Load samples into the default channels (`1` Kick, `2` Snare, `3` Hat, `4` 808):
   ```text
   :load 1 /path/to/kick.wav
   :load 2 /path/to/snare.wav
   :load 3 /path/to/hihat.wav
   :load 4 /path/to/808.wav
   ```
   Wrap paths with spaces in `"double quotes"`.
3. Need another channel? Run `:add Clap` (up to 32 channels).
4. Want to rename a channel you already added (like after loading Decent Sampler)? Focus it and press **`R`** (`Shift+r`) to prefill `:rename <ch> `, or run `:rename 5 "Decent Sampler"`.

### 2. Program a basic groove (`NORMAL` mode)
- Move with `h` / `l` (steps) and `j` / `k` (channels). Use counts like `4l` to jump 4 steps (1 beat).
- Press **`Enter`** to toggle the step under the cursor (or click it directly).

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
- **Change pattern length:** `:steps 32` for 2 bars, `:steps 64` for 4 bars, `:steps 12` for triplet/3-beat feels.
- **Change tempo:** `:bpm 140` or click/drag **BPM** in the Transport Bar.
- **Mini-preview vs step buttons:** Once a channel has Piano Roll notes, its row shows an FL-style mini-preview. Press **`Enter`** on it to open the Piano Roll, or **`gv`** (`:stepview`) to toggle raw step buttons.

## Related
- [Write Melodies & Slides](write-melodies-and-slides.md)
- [Arrange a Song](arrange-a-song.md)
- [Mix, Route & Sidechain](mix-and-route.md)
- [Ex Commands Reference](../wiki/Ex-Commands-Reference.md)
