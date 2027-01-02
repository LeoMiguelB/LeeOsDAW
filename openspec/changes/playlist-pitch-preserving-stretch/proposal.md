# Proposal

## Why

Playlist audio clips can retain a near-1x stretch ratio after being resized back to their natural source-segment duration because the ratio is derived from rounded musical ticks. Repeated stretch-and-return operations should restore canonical 1x timing without changing the source pitch or an intentional clip pitch offset.

## What Changes

- Canonicalize Playlist audio clip stretch state to an exact 1x ratio when the requested duration matches the natural duration of the remaining source segment at the current BPM.
- Add regression coverage for repeated stretch-and-return operations, rendered source pitch at non-1x and 1x ratios, and preservation of explicit clip pitch offsets.

## Capabilities

### New Capabilities

None.

### Modified Capabilities

- `realtime-stretch`: Require Playlist clip resize-to-natural-duration to restore exact 1x stretch state while retaining source pitch and any explicit clip pitch offset.

## Impact

- `src/model/Playlist.cpp`: natural-duration ratio calculation and canonical stretch state.
- `tests/test_playlist.cpp`: deterministic resize-state regression coverage.
- `tests/test_playlist_engine.cpp` and/or `tests/test_stft_stretch.cpp`: headless rendered-pitch and pitch-offset regression coverage.
- `openspec/specs/realtime-stretch/spec.md`: Playlist resize behavior contract.
