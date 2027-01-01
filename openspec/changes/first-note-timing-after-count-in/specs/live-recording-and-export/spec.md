# Spec Delta

## ADDED Requirements

### Requirement: Live MIDI recording starts at the transport downbeat
The system SHALL exclude live MIDI notes played during count-in from recorded
takes while allowing their audible monitoring, and SHALL capture notes played
from the transport downbeat at their intended musical onset.

#### Scenario: Count-in note is audible but not recorded
- **GIVEN** MIDI recording and count-in are active
- **WHEN** a live note is played before the transport reaches its start position
- **THEN** the instrument sounds the note, but the take contains no note from that pre-roll input

#### Scenario: First post-count-in note is recorded at the downbeat
- **GIVEN** MIDI recording is active and count-in has reached the transport start position
- **WHEN** a live note is played at that musical onset and then released
- **THEN** the take contains the note beginning at the expected start tick, and subsequent notes retain normal timing
