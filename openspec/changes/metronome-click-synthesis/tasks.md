# Tasks

## 1. Synthesis and focused characterization

- [x] 1.1 Replace the raw sine synthesis in `src/engine/Metronome.h` with deterministic filtered transient plus resonant body, fast attack, smooth decay, and a render-span-bounded tail; preserve additive stereo writes and existing call signatures, verified by direct helper tests.
- [x] 1.2 Add headless helper tests in `tests/test_engine_and_state.cpp` for both accents: attack ramp, transient-band energy, pitch/peak distinction, smooth start/end, repeatability, additive stereo behavior, and zero allocations under `RtAllocGuard`; verified by CI running the metronome-tagged test.

## 2. Engine integration regression

- [x] 2.1 Preserve or adjust metronome and count-in assertions in `tests/test_engine_and_state.cpp` and `tests/test_piano_roll_and_fx_engine.cpp` to verify beat placement, enable/playing gating, accented downbeats, and pre-roll clicks without depending on the old sine waveform; verified by CI running the engine metronome and count-in tests.
