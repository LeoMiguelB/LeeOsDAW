## ADDED Requirements

### Requirement: Live MIDI downbeat pickup capture at the end of count-in

The system SHALL capture live MIDI `NoteOn` events (including multi-note chords) triggered during the final bounded pre-downbeat pickup window at the end of count-in, or during the count-in-to-playback boundary block before telemetry flips `countInBarsRemaining` from `1` to `0`, when MIDI recording and playback are enabled. Notes captured in the pickup window SHALL be placed at the quantized transport start tick (tick `0` when count-in ends at bar 1). Notes triggered earlier in the count-in bar (outside the pickup window) SHALL remain audition-only and SHALL NOT be recorded into the Piano Roll.

#### Scenario: Early note-on within the pickup window snaps to downbeat tick 0
- **GIVEN** MIDI recording is enabled, metronome and `:countin 1` are active, and playback starts from tick `0`
- **WHEN** `AudioEngine` advances into the final pre-downbeat pickup window (`0 < countInRemainingTicks <= kCountInPickupWindowTicks`, `countInBarsRemaining == 1`) and a `TriggerLiveNote` NoteOn arrives
- **THEN** the note is auditioned AND recorded as an active recorded note with `startTick == 0`
- **AND** when `NoteOff` arrives after playback passes tick `0` (for example at tick `480`), the note is finalized in the channel Piano Roll with `startTick == 0` and `durationTicks == 480`

#### Scenario: Multi-note chord played within the pickup window is captured intact
- **GIVEN** MIDI recording is enabled, metronome and `:countin 1` are active, and `countInRemainingTicks` is inside the pickup window
- **WHEN** three `TriggerLiveNote` NoteOns (for example notes `60`, `64`, `67`) arrive before playback crosses tick `0`, and their NoteOffs arrive at tick `480`
- **THEN** all three notes are recorded in the channel Piano Roll at `startTick == 0` with `durationTicks == 480`

#### Scenario: Boundary-block note-on before telemetry flips is captured
- **GIVEN** MIDI recording is enabled, `:countin 1` is active, and the audio callback is stepping across the count-in end boundary where `countInRemainingTicks` is strictly less than one block duration
- **WHEN** a `TriggerLiveNote` NoteOn arrives before the callback publishes `countInBarsRemaining == 0`
- **THEN** the note is captured at tick `0` rather than dropped

#### Scenario: Mid-count-in note-on outside the pickup window is not recorded
- **GIVEN** MIDI recording is enabled, metronome and `:countin 1` are active, and `countInRemainingTicks > kCountInPickupWindowTicks`
- **WHEN** a `TriggerLiveNote` NoteOn and subsequent NoteOff arrive
- **THEN** the note is forwarded to the audio engine for auditioning only
- **AND** no note is added to the channel Piano Roll

#### Scenario: Staccato pickup note released while still in count-in does not stretch to full pattern length
- **GIVEN** a `TriggerLiveNote` NoteOn was captured during the pickup window with `startTick == 0`
- **WHEN** the matching `NoteOff` arrives while `countInBarsRemaining > 0` (so `currentPatternTickForRecording()` is still `0`)
- **THEN** the note is finalized with minimum duration `minTicks` rather than wrapping to `patLenTicks - startTick`

#### Scenario: Count-in from a non-zero start position snaps pickup note to start tick
- **GIVEN** playback starts from a seek position `T` (for example tick `960`) with `:countin 1` and metronome enabled
- **WHEN** a `TriggerLiveNote` NoteOn arrives inside the pickup window and NoteOff arrives at tick `1440`
- **THEN** the note is recorded with `startTick == 960` and `durationTicks == 480`

### Requirement: Count-in remaining tick telemetry is lock-free and always published

The system SHALL expose `TransportClock::countInRemainingTicks()` and publish it via a lock-free `std::atomic<double> countInRemainingTicks` field in `EngineTelemetry` without heap allocations or locks on the audio thread. The field SHALL be `0.0` when count-in is inactive, and SHALL be updated on every telemetry publish site in `AudioEngine` including the `activePlan == nullptr` early-return path and `SeekToTick`.

#### Scenario: Remaining ticks decrease monotonically during count-in and clamp to 0
- **GIVEN** a `TransportClock` with `countInBars = 1` at 120 BPM
- **WHEN** playback advances through the count-in bar
- **THEN** `countInRemainingTicks()` decreases monotonically from `kTicksPerBar` (3840.0) to `0.0`
- **AND** remains `0.0` after count-in completes or is cancelled

#### Scenario: Telemetry updates even when activePlan is null
- **GIVEN** an `AudioEngine` with `activePlan() == nullptr`, metronome enabled, and `countInBars = 1`
- **WHEN** `processBlock` runs during count-in
- **THEN** `telemetry().countInRemainingTicks` reflects the remaining count-in ticks rather than remaining stale at `0.0`

### Requirement: Non-RT diagnostic logging for transport and count-in MIDI recording

The system SHALL emit low-frequency Layer 1 `Logger::logInfo` diagnostics on the message thread (zero locks or allocations on the audio thread) for transport play/stop/pause/resume transitions, MIDI record arm/disarm toggles, and count-in pickup-window capture or mid-count-in drop decisions.

#### Scenario: Transport and MIDI recording transitions are logged
- **GIVEN** `Logger` is initialized to a temporary directory
- **WHEN** the user enables MIDI recording, toggles play/pause/stop, triggers a pickup-window NoteOn, and triggers a mid-count-in NoteOn
- **THEN** the log file contains Layer 1 `INFO` records for the transport transition, MIDI record toggle, pickup-window capture, and mid-count-in drop
