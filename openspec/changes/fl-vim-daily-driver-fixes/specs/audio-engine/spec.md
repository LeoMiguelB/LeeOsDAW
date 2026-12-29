# audio-engine Delta Specification

## ADDED Requirements

### Requirement: Lock-free sample-accurate playhead seeking
The system SHALL support seeking the real-time transport clock to any non-negative 960 PPQN tick position via a lock-free command on the SPSC command queue (`SetPlayheadTick`), resetting step/note/song trigger tracking to the target tick and issuing `AllNotesOff` without heap allocations, locks, or audio glitches.

#### Scenario: Seeking the playhead mid-pattern or mid-song during playback
- **WHEN** the UI thread dispatches a playhead seek to tick `7680` (Bar 3) while audio playback is running (or stopped)
- **THEN** the audio thread applies the seek at the start of the next callback with zero dynamic allocations, silences previously sounding voices, updates playhead telemetry to Bar 3, and triggers events starting at tick `7680` on schedule without re-firing earlier ticks
