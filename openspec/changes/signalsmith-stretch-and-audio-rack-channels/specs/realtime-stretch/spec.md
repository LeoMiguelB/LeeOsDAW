# Spec Delta: realtime-stretch

## MODIFIED Requirements

### Requirement: Real-time STFT phase-vocoder time-stretching with 0 ms clip latency
The system SHALL provide a `Stretch` playback mode for in-RAM Playlist audio clips using a pre-allocated multi-band phase-locked spectral time-stretcher with stereo coherence and transient preservation that reads ahead in RAM to compensate for analysis/synthesis windowing delay, delivering 0 ms effective clip latency and zero heap allocations on the real-time audio callback.

#### Scenario: Time-stretching an audio loop while preserving pitch
- **WHEN** an Audio clip is placed in `Stretch` mode with a time ratio of `1.5x` (or tempo-locked to a BPM change) and played back
- **THEN** the clip stretches smoothly in time while preserving its original pitch, transient sharpness, and stereo phase coherence, remains aligned to the grid with 0 ms clip lag, and performs zero heap allocations on the audio callback

#### Scenario: Continuous multi-loop wrap of a stretched Audio clip
- **WHEN** a `Stretch`-mode Audio clip loops seamlessly across multiple Song-mode timeline iterations
- **THEN** each loop iteration re-primes from RAM at the clip's source offset without drift, clicks, non-finite samples, or real-time heap allocations

#### Scenario: Deterministic block-size invariance of stretched output
- **WHEN** the same `Stretch`-mode Audio clip is rendered across different audio callback block sizes (for example, 64, 127, 128, 256, and 512 frames)
- **THEN** the rendered stereo output buffers remain finite and invariant across block-size boundaries within strict numerical tolerance
