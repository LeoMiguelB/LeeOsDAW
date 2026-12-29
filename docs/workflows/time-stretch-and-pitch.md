---
title: Time-Stretch & Pitch-Shift
description: Stretch audio clips in time, pitch-shift independently in semitones, or BPM-lock loops to your project tempo with 0 ms STFT Stretch.
keywords: [stretch, time-stretch, stft, pitch, pitch-shift, semitones, bpm lock, origBpm, half-time, tempo, ratio, audio clip, loop]
---

# Time-Stretch & Pitch-Shift

Use **`:stretch`** to fit Audio clips on the Playlist to any tempo or key in real time with **0 ms read-ahead latency** (no clicks, no offline pre-render).

## Quick Path

```text
:stretch <clipId> <on|off> [ratio 0.25..4.0] [semitones -24..+24] [origBpm 0..999]
```

|             |                             |                                                                        |
| :---------- | :-------------------------- | :--------------------------------------------------------------------- |
|             |                             |                                                                        |
|             |                             |                                                                        |
|             |                             |                                                                        |
|             |                             |                                                                        |
|             |                             |                                                                        |
|             |                             |                                                                        |
|             |                             |                                                                        |
|             |                             |                                                                        |
|             |                             |                                                                        |
|             |                             |                                                                        |
|             |                             |                                                                        |
| Parameter   | Range / Default             | Meaning                                                                |
| `clipId`    | `>= 1`                      | 1-based ID of the Playlist Audio clip                                  |
| `on \| off` | required                    | Enable or bypass STFT stretching                                       |
| `ratio`     | `0.25..4.0` (default `1.0`) | Time multiplier (`2.0` = half speed / 2x length; `0.5` = double speed) |
| `semitones` | `-24..+24` (default `0.0`)  | Independent pitch shift (`+12` = up 1 octave)                          |
| `origBpm`   | `0..999` (default `0`)      | Set sample's native BPM to **auto-lock** to project `:bpm`             |

---

## FL-Style Interactive Stretching (Playlist)

| Action | Keys / Command | Behavior |
| :--- | :--- | :--- |
| Toggle Stretch Mode | `T` (`[STRETCH]` header badge) | Switches `[count]>`/`[count]<` and right-edge mouse drag on Audio clips between trim (OFF) and pitch-preserving stretch (ON, single undo transaction) |
| Direct 1-key stretch | `[count]{` / `[count]}` | Always stretches the Audio clip under the cursor shorter / longer by `count * playlistSnap` (even when Stretch Mode is OFF) |
| Exact bar fit | `:fit <bars>` (`0.125..256.0`) | Snaps the Audio clip under the cursor to an exact bar count (e.g. `:fit 4`, `:fit 2.5`) |

All interactive stretches preserve `pitchSemitones`, scale `stretchRatio` multiplicatively clamped to `[0.25x, 4.0x]` (clamping clip duration to the achievable range), and auto-stamp `originalBpm` to the project BPM when unset so future `:bpm` changes keep the clip locked.

---

## Common Workflows

### Lock a loop to your project tempo
```text
:clip audio 2 1 /path/to/break_128bpm.wav ins5
:stretch 1 on 1.0 0 128
:bpm 140
```
The clip automatically follows future `:bpm` changes in real time.

### Half-time or double-time without changing pitch
```text
:stretch 1 on 2.0 0    # 2x duration (half-time), original pitch
:stretch 1 on 0.5 0    # 0.5x duration (double-time), original pitch
```

### Pitch-shift without changing speed
```text
:stretch 1 on 1.0 7    # Up a perfect fifth (+7 semitones)
:stretch 1 on 1.0 -12  # Down an octave (-12 semitones)
```

### Bypass stretching
```text
:stretch 1 off
```

---

## Tips
- **Transpose MIDI/Piano Roll notes instead?** Audio clip `:stretch` is for WAV/AIFF/FLAC/OGG clips. For Piano Roll notes, select them in `VISUAL` mode and press `K`/`J` (`±1` semitone) or `Ctrl-k`/`Ctrl-j` (`±12`).
- **Glitch-free updates:** Changes compile off the audio thread and swap in lock-free during playback.

## Related
- [Arrange a Song](arrange-a-song.md)
- [Write Melodies & Slides](write-melodies-and-slides.md)
- [Ex Commands Reference](../wiki/Ex-Commands-Reference.md)
