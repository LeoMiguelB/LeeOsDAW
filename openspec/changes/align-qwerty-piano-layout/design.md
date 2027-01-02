# Design: Align DAW QWERTY Piano Layout

## Decisions

### 1. Chromatic Key-to-Semitone Table (`src/model/QwertyPiano.h`)
Replace the two-row chromatic switch with the 17-key plugin piano-row mapping (semitone offsets relative to `baseC = (clamp(baseOctave, 0, 8) + 1) * 12`):

| Key | Semitone | Note (Oct 4) |
| :--- | ---: | :--- |
| `a` | 0 | C4 |
| `w` | 1 | C#4 |
| `s` | 2 | D4 |
| `e` | 3 | D#4 |
| `d` | 4 | E4 |
| `f` | 5 | F4 |
| `t` | 6 | F#4 |
| `g` | 7 | G4 |
| `y` | 8 | G#4 |
| `h` | 9 | A4 |
| `u` | 10 | A#4 |
| `j` | 11 | B4 |
| `k` | 12 | C5 |
| `o` | 13 | C#5 |
| `l` | 14 | D5 |
| `p` | 15 | D#5 |
| `;` | 16 | E5 |

All other keys return `-1` in `Chromatic` mode.

### 2. Octave Shift Bindings (`src/model/ModalInputRouter.cpp`)
- Keep `[` / `Left` (octave down) and `]` / `Right` (octave up) in all `PLAY` modes so existing muscle memory and scale-locked mode continue to work.
- Add `z` (octave down) and `x` (octave up) when `qwertyConfig_.scale == QwertyScale::Chromatic`, releasing held notes cleanly via `releaseActiveQwertyNotes(cmds)` before decrementing/incrementing `baseOctave` (clamped `[0, 8]`).
- Keep scale-locked mode unchanged so `z`/`x` remain playable scale degrees there.

### 3. Status Badge (`src/model/QwertyPiano.h`)
- In `formatStatusBadge`, query `'a'` and `';'` when `scale == QwertyScale::Chromatic`, and `'z'` and `'p'` otherwise.
- At default `baseOctave = 4`, chromatic mode shows `PLAY [Oct C4-E5 | Vel 100 | Chromatic]`.

## Test Seams
Pure deterministic unit tests in `tests/test_vim_router.cpp` exercise `ModalInputRouter` + `QwertyPianoConfig` headlessly with zero audio/MIDI/GUI dependencies:
- Every chromatic key (`a, w, s, e, d, f, t, g, y, h, u, j, k, o, l, p, ;`) maps to `60..76` at `baseOctave = 4`.
- Unmapped keys (e.g., `q`, `c`, `v`) return no note commands in chromatic mode.
- `z`/`x` shift octave down/up in chromatic mode, emit `NoteOff` for held notes before shifting, and clamp to `[0, 8]`.
- `[`/`]` and `Left`/`Right` continue to shift octave.
- Scale-locked mode still maps `z`/`x` as scale degrees and displays `C# Major` / `REC` in the badge.
- Chromatic status badge shows `C4-E5`.
