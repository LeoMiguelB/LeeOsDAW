# Tasks

## 1. Canonicalize Playlist resize state

- [x] 1.1 Update sample-backed Playlist stretching to store exact `1.0x` and rounded natural duration on a natural-length return; add repeated-cycle unit coverage for stretch ratio, duration, and unchanged `pitchSemitones` in `tests/test_playlist.cpp`, verified by the Playlist model test suite.

## 2. Verify rendered pitch

- [x] 2.1 Add deterministic headless Playlist audio-render regressions for a non-1x stretch and return to 1x, with zero and explicit pitch offsets; verify steady-state measured pitch and finite output in `tests/test_playlist_engine.cpp` or `tests/test_stft_stretch.cpp`.

## 3. Update user documentation

- [x] 3.1 Document natural-duration reset and independent pitch-offset behavior in `docs/wiki/Playlist-and-Stretch.md` and `docs/workflows/time-stretch-and-pitch.md`; update related entries in `docs/index.md`, `docs/keywords.md`, and README documentation links, verifying the guidance is consistent and links resolve.
