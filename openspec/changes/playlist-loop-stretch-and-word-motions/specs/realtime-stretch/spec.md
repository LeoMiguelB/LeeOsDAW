## MODIFIED Requirements

### Requirement: Real-time STFT phase-vocoder time-stretching with 0 ms clip latency
The system SHALL provide a `Stretch` playback mode for in-RAM Playlist audio clips using a pre-allocated STFT phase-vocoder that reads ahead in RAM to compensate for FFT windowing delay, delivering 0 ms effective clip latency on the real-time audio callback. Across Song-mode loop wraps, the STFT stretcher SHALL re-prime cleanly from the clip's source offset on every new loop iteration with zero real-time heap allocations.

#### Scenario: Time-stretching an audio loop while preserving pitch
- **WHEN** an Audio clip is placed in `Stretch` mode with a time ratio of `1.5x` (or tempo-locked to a BPM change) and played back
- **THEN** the clip stretches smoothly in time while preserving its original pitch, remains aligned to the grid with 0 ms clip lag, and performs zero heap allocations on the audio callback

#### Scenario: Looping an STFT-stretched Audio clip across multiple Song iterations
- **WHEN** an STFT-stretched Audio clip plays across three consecutive Song-mode loop wraps under arbitrary block sizes
- **THEN** the stretcher re-primes on each new loop wrap without allocating memory, producing consistent, finite, non-silent audio on every loop iteration

### Requirement: Live BPM-locked clip stretching
The system SHALL allow `Stretch`-mode Audio clips tagged with an original BPM to automatically adjust their time-stretch ratio whenever project BPM changes. Interactive Playlist stretching SHALL enable pitch-preserving STFT stretching (preserving `pitchSemitones`), scale `stretchRatio` multiplicatively clamped to `[0.25x, 4.0x]` (clamping clip duration to the achievable range), and auto-stamp `originalBpm` to the current BPM when unset (`0.0`).

#### Scenario: Changing project BPM while a stretched loop plays
- **WHEN** a 2-bar Audio clip in `Stretch` mode is playing at 120 BPM and the user changes tempo to 140 BPM via `:bpm 140`
- **THEN** the clip speeds up seamlessly to remain locked to the 2-bar grid while maintaining its original pitch

#### Scenario: Interactive stretch clamps ratio and auto-stamps original BPM
- **WHEN** a user stretches an Audio clip (including a previously sliced or trimmed clip with `originalBpm == 0.0`) via `}`, right-edge drag in Stretch mode, or `:fit <bars>` and later changes project tempo via `:bpm`
- **THEN** `stretchRatio` scales multiplicatively within `[0.25x, 4.0x]` (with `durationTicks` clamped to the achievable range), existing `pitchSemitones` is preserved, `originalBpm` is stamped to the project BPM at stretch time, and subsequent `:bpm` changes keep the clip locked to the grid
