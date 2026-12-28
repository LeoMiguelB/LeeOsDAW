# live-recording-and-export Specification

## Purpose

Provides lock-free armed hardware audio input recording via a pre-allocated SPSC ring buffer to a background WAV writer thread, plus deterministic offline WAV export in 32-bit IEEE float and 16-bit TPDF-dithered PCM formats.

## Requirements

### Requirement: Lock-free armed audio input recording to disk
The system SHALL allow arming a mixer insert strip to capture live stereo/mono audio input during playback into a pre-allocated lock-free SPSC ring buffer drained by a background disk-writer thread into a WAV file without blocking or allocating on the audio callback.

#### Scenario: Recording an armed take and auto-importing as a Playlist clip
- **WHEN** the user arms Insert 01 (`:arm ins1`), starts recording (`:rec`), streams audio input for 2 seconds, and stops recording
- **THEN** the audio callback pushes input frames wait-free with zero allocations, the background writer flushes a valid WAV file to disk, and the take is automatically added as an Audio clip on the Playlist

#### Scenario: Recording ring-buffer overrun handling
- **WHEN** the background disk writer temporarily falls behind and the recording ring buffer fills
- **THEN** the audio callback drops excess capture frames non-blockingly, increments an atomic overrun counter surfaced to the UI, and never stalls audio playback

### Requirement: Deterministic offline WAV bounce (32-bit float and 16-bit PCM with TPDF dither)
The system SHALL provide an offline bounce engine (`:export <path> [32f|16b]`) that renders the active Song or Pattern deterministically faster than real time into a standard stereo WAV file in either 32-bit IEEE float format or 16-bit signed PCM format with TPDF dithering.

#### Scenario: Bouncing a Song to 32-bit float WAV
- **WHEN** the user executes `:export mix.wav 32f` on a Song arrangement
- **THEN** the exporter steps the engine deterministically from tick 0 through the end of the last clip (including PDC latency tail flush) and writes a valid 32-bit IEEE float stereo WAV file whose audio matches live headless playback

#### Scenario: Bouncing a Song to 16-bit PCM WAV with TPDF dithering
- **WHEN** the user executes `:export master.wav 16b`
- **THEN** the exporter applies deterministic triangular probability density function (TPDF) dither before 16-bit quantization and writes a valid 16-bit PCM stereo WAV file free of low-level quantization distortion harmonics
