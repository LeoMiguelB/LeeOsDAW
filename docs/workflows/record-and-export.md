---
title: Record & Export
description: Arm a mixer insert to record live audio directly onto the Playlist, and bounce offline 32-bit float or 16-bit TPDF-dithered WAV files.
keywords: [record, rec, arm, take, mic, vocal, input, live recording, export, bounce, render, wav, 32f, 16b, float, dither, tpdf, master, pdc tail]
---

# Record & Export

Capture live hardware audio without glitching playback, and bounce deterministic offline WAV masters.

## Quick Path

| Task | Command |
| :--- | :--- |
| Arm a mixer insert for recording | `:arm ins6` (disarm: `:arm off` or `:arm 0`), or right-click a Mixer strip |
| Start / stop live recording | Click persistent **`REC`** button in Transport Bar (shows `ARM:I<n>`), or `:rec [path.wav]` |
| Export 32-bit float WAV (default) | `:export <path.wav> 32f`, or `:export` / `:export!` for native OS Save dialog |
| Export 16-bit PCM WAV + TPDF dither | `:export <path.wav> 16b` |

---

## Workflow 1: Record a Live Audio Take

1. **Arm the target mixer insert:**
   ```text
   :arm ins6
   ```
2. **Start recording:** Click the persistent **`REC`** toggle button in the Transport Bar (which displays `ARM:I6` and auto-generates `recordings/take_YYYYMMDD_HHMMSS.wav`), or run `:rec`:
   ```text
   :rec vocal_take1.wav
   ```
   Press **`Space`** to play along with your beat or arrangement while recording.
3. **Stop recording:** Click **`REC`** again or run `:rec`:
   ```text
   :rec
   ```
   As soon as the background disk writer closes the WAV file, LeeOsDAW **automatically imports the take onto your Playlist** as an Audio clip starting at the exact tick you began, routed to your armed insert.
4. **Disarm when finished:**
   ```text
   :arm off
   ```

> Audio streams from the real-time thread through a pre-allocated wait-free ring buffer (65,536 stereo frames), so disk I/O never interrupts playback.

---

## Workflow 2: Record Live MIDI with Count-In

1. Enable the metronome and choose a count-in length:
   ```text
   :metronome on
   :countin 1
   ```
2. Arm live MIDI recording with `Ctrl-r` or `:midirec`, then start playback.
   Notes played early in the count-in remain audible for monitoring and are not
   written into the take.
3. Play the first take note or chord on the transport downbeat. Notes played
   within the final pre-downbeat pickup window (1 sixteenth note / 240 ticks
   before count-in ends, 125 ms at 120 BPM) or during the boundary block are
   captured and snapped cleanly to the transport start tick (tick `0` from
   bar 1).

---

## Workflow 3: Bounce to WAV (`:export`)

1. Check your transport mode (`Ctrl-t` or `:mode`):
   - **`SONG` mode:** Exports the full Playlist from Bar 1 to the end of the last clip (with Pattern clips, STFT-stretched Audio clips, Automation ramps, sends, sidechain, and FX).
   - **`PAT` mode:** Exports one full loop of the currently active Pattern.
2. Run `:export` (with no path or `:export!` to open the native OS Save dialog, or specify a path directly):
   ```text
   # Open native OS Save dialog
   :export

   # Full headroom for mastering or stems
   :export my_track_32f.wav 32f

   # CD / streaming-ready with deterministic TPDF dithering
   :export "my_track_16bit.wav" 16b
   ```

- **Automatic PDC tail flush:** Mixer latency is appended automatically so delayed FX tails and reverbs are never cut off.
- **Async progress screen & cancel:** Export runs off the UI thread with a live progress overlay (filename, phase, bar, percentage, frame count). Press `Esc` or click **Cancel** to abort and remove any partial WAV file.
- **Sandboxed plugin safety:** Offline export uses a `500 ms` per-block worker deadline and fails loudly if a plugin worker crashes mid-bounce.

## Related
- [Arrange a Song](arrange-a-song.md)
- [Mix, Route & Sidechain](mix-and-route.md)
- [Recording & Export Deep Reference](../wiki/Recording-and-Export.md)

## Set Default Recordings & Export Directories

- Open `:paths 3` (**Recordings & Export**).
- Select **Recordings Directory** or **Export Directory** and press `a`/`Enter` to choose a folder with the Unified Directory Picker (or `Ctrl-o` for the OS dialog).
- Press `d`/`x`/`Backspace` to reset back to project-relative / temporary defaults.
- When set, `:rec` writes timestamped takes into `recordingsDir`, and `:export` / `:export mix.wav` uses `exportDir`.
