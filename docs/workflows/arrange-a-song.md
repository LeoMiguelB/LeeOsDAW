---
title: Arrange a Song
description: Build multiple patterns, switch between Pattern and Song mode, place Pattern/Audio/Automation clips, slice, mute, resize, and duplicate sections.
keywords: [arrange, arrangement, song, playlist, ga, pattern, pat, patclone, patdel, patrename, mode, ctrl-t, clip, audio clip, cliproute, clipgain, stretch, drag and drop, drop audio, move clip, waveform, gf, pattern clip, automation, auto, breakpoints, pan automation, fade, slice, split, chop, resize, prolong, shorten, mute clip, visual, copy, paste]
---

# Arrange a Song

Turn your loops into a full track using the **64-pattern bank** and the **16-track Song Playlist**.

## Quick Path

| Task | Where | Keys / Command |
| :--- | :--- | :--- |
| Create / switch pattern | Anywhere (`NORMAL` / Transport / `COMMAND`) | `]p`/`[p` (cycle live patterns), `gn` (new), Transport `Pat N` click/wheel/right-click menu, or `:pat <1..64> [name]` |
| Clone / delete / rename pattern | Anywhere (`COMMAND`) | `:patclone [<idx> [name]]`, `:patdel <idx>`, `:patrename [<idx>] <name>` |
| Open / hide Playlist | Anywhere (`NORMAL`) | `ga` or `:playlist` |
| Switch `PAT` ↔ `SONG` mode | Anywhere (`NORMAL`) | `Ctrl-t` or `:mode pat\|song` |
| Place / remove Pattern clip | Playlist (`NORMAL` / `INSERT`) | `Enter` (or `i` for Insert mode: `Space`/`Enter` place & advance, `x` delete) or `:clip pat <trk> <bar> <pat> [bars]` |
| Place Audio clip | Playlist or `COMMAND` | Drag-and-drop (OS/Browser), `gf` / `:pick`, or `:clip audio <trk> <bar> <path> [master\|ins]` |
| Re-route / gain / stretch Audio clip | Playlist (right-click) or `COMMAND` | `:cliproute [id] <master\|ins>`, `:clipgain [id] <dB>`, `:stretch [id] on\|off ...`, `:fit <bars>` (`0.125..256.0`) |
| Toggle Stretch mode / direct stretch | Playlist (`NORMAL` / mouse) | `T` (`[STRETCH]` badge) toggles `<`/`>` & right-edge drag; `{`/`}` always stretch Audio clips |
| Navigate by word / chunk | All panes (`NORMAL` / `VISUAL`) | `[count]w`/`b`/`e` (musical tokens), `[count]W`/`B` (grid chunks; Mixer bare `b` stays FX bypass) |
| Move existing clip | Playlist (mouse) | Drag clip (`4 px` threshold, snaps with grab offset, undoable) |
| Scroll / zoom viewport | Playlist (mouse) | `Wheel` tracks, `Shift+Wheel` bars, `Ctrl+Wheel` zoom (`4`/`8`/`16`/`32` bars) |
| Seek playhead | Playlist (mouse / keys) | Click top bar/beat ruler, or `g<Space>` to seek & play from cursor |
| Add / edit automation clip | Mixer (right-click) / Playlist / `COMMAND` | Mixer strip right-click **Create Automation Clip (Gain/Pan)**, `:auto [pan] ...`, drag breakpoints, right-click to add/delete points |
| Slice clip at cursor | Playlist (`NORMAL`) | `S` (`Shift+s`) |
| Mute / delete clip | Playlist (`NORMAL`) | `m` / `x` (deletes any clip overlapping cursor) |
| Resize clip(s) | Playlist (`NORMAL` / `VISUAL`) | `[count]<` / `[count]>` |
| Change Playlist grid snap | Playlist (`NORMAL`) | `gs` or `:snap pl <val>` |

---

## Steps

### 1. Build separate patterns
Each pattern (`1..64`) has its own step grid, Piano Roll notes, and step length:
```text
:pat 1 "Main Groove"
:pat 2 "Drum Fill"
:patclone 1 "Chorus"       # Clone Pattern 1 into the first free slot and select it
:patrename 2 "Bridge Fill" # Rename Pattern 2 (omitting index renames active pattern)
:patdel 2                  # Tombstone Pattern 2 (keeps indices stable; removes its clips)
```

### 2. Open the Playlist & place Pattern clips
1. Press **`ga`** (or run `:playlist`) to open and focus the Playlist.
2. Navigate with `h`/`l` (default snap `bar` = 1 bar) and `j`/`k` (Tracks `1..16`). Jump to start/end with `0`/`^`/`$`.
3. Press **`Enter`** to place or remove a clip of the **active pattern** at the cursor.
   Or place multi-bar clips directly:
   ```text
   :clip pat 1 1 1 4     # Track 1, Bar 1: Pattern 1 for 4 bars
   :clip pat 1 5 2 1     # Track 1, Bar 5: Pattern 2 for 1 bar
   ```

### 3. Add Audio clips & Automation ramps
- **Audio clip** (routed to **`Master` (`0`)** by default; async decode with `[Loading...]` placeholder and 64-bin normalized waveform):
  - **OS file manager drag-and-drop:** Drag one or more audio files onto the Playlist grid (multi-file drops stack across consecutive tracks with snap-aligned ghost previews). Note: terminal file managers (`yazi`, `lf`) cannot emit X11 XDND drops — use `gf`, `Ctrl-v`, or `Ctrl-o` instead.
  - **Browser drag-and-drop:** Drag any audio item from the docked Browser (`gb`) onto the Playlist.
  - **Context-aware Sample Picker (`gf` / `:pick`):** With the Playlist focused, `gf` targets the Playlist cursor (`Enter` drops & closes, `Ctrl-Enter` drops & advances track while staying open, `Shift-Enter` drops on next track & closes, `Ctrl-o` opens the native OS file dialog).
  - **Ex command:**
    ```text
    :clip audio 2 1 /path/to/drum_loop.wav        # routes to Master (0)
    :clip audio 3 5 /path/to/vocal.wav ins5       # explicit insert routing
    ```
  - **Post-drop editing:** Audio clips display `#<id> [M|I<n>]` badges (and full id/route/gain/stretch readout in the Playlist header). Right-click an Audio clip or run `:cliproute [clipId] <master|ins1..ins16>`, `:clipgain [clipId] <-60..+12>`, or cursor-targeted `:stretch <on|off> [ratio] [semi] [origBpm]`.
- **Automation clip** (linear gain ramp by default, or pan ramp with `pan`; values `0.0` to `1.0`, `0.5` = center pan):
  - Right-click any Mixer strip to **Create Automation Clip (Gain)** or **(Pan)** directly onto the Playlist, or run `:auto`:
  ```text
  :auto 4 1 4 ins5 0.0 1.0      # 4-bar fade-in on Insert 5
  :auto 4 17 2 master 1.0 0.0   # 2-bar Master gain fade-out at Bar 17
  :auto pan 4 1 4 ins5 0.0 1.0  # 4-bar pan sweep left-to-right on Insert 5
  ```
  - **Edit breakpoints directly:** Left-drag breakpoint nodes (single coalesced undo step), right-click empty clip area to insert a breakpoint, or right-click an interior breakpoint to delete it.

### 4. Edit clips: move, slice, mute, resize & duplicate
- **Move a clip with the mouse:** Drag any Pattern, Audio, or Automation clip (`4 px` threshold) to reposition it across tracks and snapped bars with grab-offset preservation and a yellow ghost outline (`u` undoes). Clicking a clip without dragging selects it without deleting.
- **Slice (chop) a clip:** Move the cursor where you want the cut (adjust snap with `gs` or `:snap pl 1/2` for mid-bar cuts) and press **`S`** (`Shift+s`). Strictly inside a sliceable clip, the Playlist draws a vertical cut line and top notch caret on the cursor's exact left edge and shows `Cut @ Bar B.b (S)` in the header. Slicing an Audio clip advances the right half's `sourceOffsetSamples` and recomputes windowed 64-bin waveforms for both halves.
- **Stretch or trim a clip:** Press **`T`** to toggle **`[STRETCH]`** mode so `[count]<`/`>` and right-edge mouse drags time-stretch Audio clips (single undo step) instead of trimming; press **`[count]{`/`}`** or run **`:fit <bars>`** to stretch directly regardless of `T`.
- **Mute a clip:** Press **`m`** to mute/unmute the clip under the cursor.
- **Resize a clip:** Press **`[count]<`** / **`[count]>`** to shorten or prolong by Playlist snap units.
- **Copy an entire section (multi-track):**
  1. Press **`v`** on the top-left corner of your chorus (e.g., Track 1, Bar 5).
  2. Expand across tracks and bars (`3j`, `3l`).
  3. Press **`y`** to yank -> jump to Bar 17 -> press **`p`** to paste.
  4. Use **`[count]<`** / **`[count]>`** while still in `VISUAL` to bulk-resize all highlighted clips, or **`d`/`x`** to delete.

### 5. Play the Song
Press **`Ctrl-t`** (or run `:mode song`) so the Transport Bar shows **`SONG`**, then press **`Space`** to play (or **`Ctrl+Space`** to pause in place).

---

## Tips
- **Zoom down to 1 bar & fine snaps:** Use `zi` / `Ctrl-=` (zoom in to `1` bar), `zo` / `Ctrl--` (zoom out to `32` bars), `z0` / `Ctrl-0` (reset `8` bars), `zf` (fit song), and `zz` (center on cursor). At `1/32` and `none`, sub-bar grid lines appear adaptively when zoomed in, and right-edge drag respects fine snaps down to `15` ticks.
- **Interactive Grab mode (`GRAB`):** Press **`t`** (Grab-Stretch Audio clip), **`r`** (Grab-Resize; **`T`** flips Trim ↔ Stretch live), or **`M`** (Grab-Move across tracks & timeline). Drive with Vim motions (`h`/`l`, `H`/`L`, `w`/`b`/`e`, `j`/`k`/`gg`/`G` for Move) and `gs` mid-grab; **`Enter`** commits as 1 undo step, **`Esc`** rolls back cleanly.
- **Audition from a cut:** Press **`S`** while transport is stopped to split a clip and jump the playhead to the cut tick; slicing during playback never moves the playhead.
- **Looping one pattern while editing:** Press **`Ctrl-t`** back to **`PAT`** mode to loop just the active pattern without touching your arrangement.
- **Time-stretch an Audio clip:** See [Time-Stretch & Pitch-Shift](time-stretch-and-pitch.md).

## Related
- [Time-Stretch & Pitch-Shift](time-stretch-and-pitch.md)
- [Record & Export](record-and-export.md)
- [Playlist & Stretch Deep Reference](../wiki/Playlist-and-Stretch.md)
