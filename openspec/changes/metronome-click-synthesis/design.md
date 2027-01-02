# Design

## Context

The click is synthesized inline in `Metronome.h`; the engine calls it at each beat event with only the samples remaining in the current output block. Keep the helper and its additive stereo contract so event placement, metronome gating, and count-in scheduling remain unchanged.

## Goals / Non-Goals

**Goals:**

- Produce a deterministic click with a transient and resonant body, distinct accent level/pitch, and smooth start and end.
- Keep all synthesis bounded and allocation-free, with no locks or shared mutable state.
- Preserve operation when a click has less than its nominal 30 ms available before the end of the current block.

**Non-Goals:**

- Change beat detection, scheduling, count-in behavior, click controls, or add sample assets.
- Carry click voices across callbacks; the helper renders only within the output span passed by its existing caller.

## Decisions

### Stateless deterministic transient

Generate noise from a small integer hash of the sample index and filter it with fixed-coefficient scalar state local to the render call. This avoids random-number generators, shared state, and per-click allocations while providing repeatable high-frequency transient energy. A stateful noise source shared across clicks was rejected because it would complicate determinism and thread-safety without improving this short transient.

### Pitched resonant body and envelope

Retain an accent-dependent pitched oscillator as the body, using a higher body frequency and stronger level for accented beats. Mix it with the filtered transient under a short attack and decaying envelope. Bound synthesis to `min(30 ms, numSamples)`; shape the tail to reach silence across the available render span, including when a beat lands near a callback boundary. This avoids a discontinuity at the end of the supplied buffer without adding persistent click-voice state.

### Test seams

Exercise the synthesis helper directly with headless buffers in `test_engine_and_state.cpp`: compare repeated renders, accent pitch/peak, transient band energy, attack and tail behavior, additive stereo output, and zero allocations under `RtAllocGuard`. Retain the engine-level metronome and count-in tests for event sample placement, gating, accent logic, and clicks during pre-roll; adjust peak thresholds only if needed for the new waveform. Existing tests assert click peaks and placement rather than the old sine spectrum. No audio device or display server is required.

Alternatives considered: PCM assets violate the no-assets requirement; persistent click voices across callbacks add engine state and overlap management; a pure oscillator retains the existing beeper quality and lacks the requested transient.

## Risks / Trade-offs

- **A click near a callback boundary can be shorter than 30 ms** → Fade over the actual available span and test boundary samples, rather than allowing a hard truncation or adding persistent voices.
- **Transient filter tuning can mask the pitched body or add excessive brightness** → Assert measurable transient-band energy while checking accented/regular pitch and peak distinction in headless tests.
- **Existing peak-only engine tests may be sensitive to the new waveform** → Preserve their placement and gating intent; characterize waveform details in direct synthesis tests instead of brittle engine-level spectral checks.

## Migration Plan

No persisted data, command interface, or dependency changes. Replace synthesis in place; rollback consists of reverting the helper and its focused tests.
