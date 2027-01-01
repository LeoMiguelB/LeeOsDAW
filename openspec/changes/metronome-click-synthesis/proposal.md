# Proposal

## Why

The metronome's instantaneous 1760 Hz/880 Hz sine clicks sound like beeps and can produce abrupt boundary artifacts. A short synthesized wood/rim-style tick will improve clarity while preserving sample-accurate beat placement and real-time safety.

## What Changes

- Replace the bare sine click with a deterministic, heap-free transient and resonant body, shaped by a fast attack and smooth decay.
- Preserve additive stereo writes, existing call sites, beat gating, click duration near 30 ms, and the louder/higher-pitched accented beat.
- Preserve existing beat-placement and gating checks; add headless coverage for attack, transient energy, accent distinction, and click boundaries.

## Capabilities

### New Capabilities

None.

### Modified Capabilities

- `audio-engine`: Specify synthesized metronome click character, boundary behavior, beat distinction, and real-time constraints.

## Impact

- `src/engine/Metronome.h` synthesis and existing metronome call sites.
- Metronome assertions in `tests/test_engine_and_state.cpp` and `tests/test_piano_roll_and_fx_engine.cpp`.
- No new assets, runtime dependencies, user controls, or user-facing workflow changes.
