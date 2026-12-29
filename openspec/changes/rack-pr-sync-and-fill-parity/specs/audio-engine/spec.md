# Spec Delta

## ADDED Requirements

### Requirement: Step evaluation independent of Piano Roll content
The real-time engine SHALL evaluate step-sequence hits on every channel regardless of whether that channel has Piano Roll notes, in both Pattern mode (live step loop) and Song mode (compiled playlist plan). Step hits SHALL remain nominal pitch 60, velocity 1.0, NoteOn-only.

#### Scenario: Step and Piano Roll note coincide
- **WHEN** a channel has a step hit and a Piano Roll note at the same tick during playback
- **THEN** both events fire at that tick (the step as a nominal-pitch trigger, the note at its authored pitch/velocity)

### Requirement: Absolute song-position telemetry
The engine SHALL publish the absolute, unwrapped transport tick (monotonically advancing while playing, reset on stop-rewind) in addition to the existing pattern-wrapped playhead telemetry, so the Playlist can derive song position independent of active pattern length.

#### Scenario: Telemetry advances past pattern length
- **WHEN** playback runs longer than one pattern loop in Song mode
- **THEN** the absolute song tick exceeds the pattern length in ticks while the song remains playing
