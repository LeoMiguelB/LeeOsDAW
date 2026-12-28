# realtime-stretch Specification

## Purpose

Provides pre-allocated real-time STFT phase-vocoder time-stretching and pitch-shifting for in-RAM Playlist audio clips with 0 ms clip playback latency and live tempo-synced pitch preservation.

## Requirements

### Requirement: Real-time STFT phase-vocoder time-stretching with 0 ms clip latency
The system SHALL provide a `Stretch` playback mode for in-RAM Playlist audio clips using a pre-allocated STFT phase-vocoder that reads ahead in RAM to compensate for FFT windowing delay, delivering 0 ms effective clip latency on the real-time audio callback.

#### Scenario: Time-stretching an audio loop while preserving pitch
- **WHEN** an Audio clip is placed in `Stretch` mode with a time ratio of `1.5x` (or tempo-locked to a BPM change) and played back
- **THEN** the clip stretches smoothly in time while preserving its original pitch, remains aligned to the grid with 0 ms clip lag, and performs zero heap allocations on the audio callback

### Requirement: Independent real-time pitch shifting and creative spectral stretching
The system SHALL allow each `Stretch`-mode Audio clip to specify an independent pitch offset in semitones (`-24..+24`) and stretch ratio (`0.25x..4.0x`), updating smoothly without clicks or non-finite output samples.

#### Scenario: Shifting pitch without changing clip duration
- **WHEN** the user sets a `Stretch`-mode Audio clip's pitch offset to `+7` semitones while keeping its clip duration fixed
- **THEN** the clip plays back pitched up a perfect fifth over the exact same musical bar length with finite, artifact-bounded output

### Requirement: Live BPM-locked clip stretching
The system SHALL allow `Stretch`-mode Audio clips tagged with an original BPM (or beat length) to automatically adjust their time-stretch ratio whenever project BPM changes during playback.

#### Scenario: Changing project BPM while a stretched loop plays
- **WHEN** a 2-bar Audio clip in `Stretch` mode is playing at 120 BPM and the user changes tempo to 140 BPM via `:bpm 140`
- **THEN** the clip speeds up seamlessly to remain locked to the 2-bar grid while maintaining its original pitch
