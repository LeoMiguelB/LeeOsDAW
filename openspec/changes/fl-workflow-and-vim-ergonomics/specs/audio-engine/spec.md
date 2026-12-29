# Spec Delta

## ADDED Requirements

### Requirement: FL-style Stop-and-rewind versus Pause-in-place transport control
The system SHALL distinguish Stop-and-rewind transport commands from Pause-in-place commands. Stopping transport SHALL halt playback, emit All Notes Off to silence active voices, and reset the transport clock and published telemetry to tick `0` (`1:1:1`, step `0`). Pausing transport SHALL halt playback while preserving the current playhead tick so resuming continues from that exact position.

#### Scenario: Stopping playback rewinds to the beginning
- **WHEN** transport playback advances partway through a pattern or song and the user triggers Stop-and-rewind (`Space` or Transport Bar Stop)
- **THEN** playback stops, active voices receive All Notes Off, the playhead resets to tick `0` (`1:1:1`), and starting playback again begins from tick `0`

#### Scenario: Pausing playback preserves playhead position for resume
- **WHEN** transport playback advances partway through a pattern or song and the user triggers Pause-in-place (`Ctrl+Space` or Transport Bar Pause)
- **THEN** playback halts without resetting the playhead tick, and resuming playback continues from the paused tick
