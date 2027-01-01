# Design

## Context

See proposal.md - Why. `stretchAudioClipToDuration` derives a sample-backed ratio from the requested ticks and the remaining source frames. Tick durations are rounded; playback passes both stretch ratio and `pitchSemitones` to the stretcher whenever stretch mode is enabled. The no-stretcher playback path does not apply the clip pitch offset.

## Goals / Non-Goals

**Goals:**
- Canonicalize a resize that matches the rounded natural duration of the current source segment to exactly `1.0x`.
- Preserve stretch-enabled playback and leave `pitchSemitones` unchanged, including at the canonical `1.0x` ratio.
- Verify model state and rendered pitch through deterministic, headless test seams.

**Non-Goals:**
- Change pitch-offset controls or stretch behavior outside Playlist audio clips.
- Change source-segment selection, BPM-lock semantics, or resize behavior when source metadata is unavailable.

## Decisions

- Compare the clamped requested tick duration with the nearest integral natural tick duration computed from remaining source frames and current BPM. On equality, store that natural duration and an exact `1.0f` ratio; otherwise retain existing ratio calculation and clamping. This handles musical-tick rounding without treating nearby but distinct resize targets as natural length.
- Keep `stretchEnabled` true after the reset. Disabling it would route audio through direct sample playback, which bypasses the existing clip pitch-offset processing.
- Test repeated resize cycles and stored pitch offset in the pure `PlaylistModel::stretchAudioClipToDuration` seam. Add headless `AudioEngine::processBlock` rendering coverage using a deterministic sine sample to measure pitch at a non-1x ratio and after return, both with zero offset and with an explicit offset.

## Risks / Trade-offs

- [Rounded natural length can differ slightly from the exact source duration] → Use the nearest whole tick as the canonical duration, consistent with the Playlist timeline's integer tick representation.
- [A rendered-pitch test can be sensitive to STFT startup transients] → Measure steady-state output after the stretcher has advanced beyond its onset region, using the existing frequency-estimation pattern.

## Migration Plan

No persisted data migration is needed; clip fields already store duration, stretch ratio, enabled state, BPM, and pitch offset. Existing projects retain their saved state until a user resizes a clip to its natural duration.
