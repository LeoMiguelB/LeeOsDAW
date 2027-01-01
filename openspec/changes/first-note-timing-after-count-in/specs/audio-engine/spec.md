# Spec Delta

## ADDED Requirements

### Requirement: Live MIDI monitoring remains available during count-in
The system SHALL render live MIDI note input for audible monitoring during
count-in at its normal event sample offset, while continuing to gate scheduled
pattern and song events until the transport start position.

#### Scenario: Live note during count-in is audible but does not advance playback
- **GIVEN** transport is in count-in pre-roll
- **WHEN** a live MIDI note-on is received
- **THEN** the instrument receives it at the event's sample offset in the current audio block, and scheduled pattern/song events remain gated until the downbeat

#### Scenario: Live note timing is unchanged without count-in
- **GIVEN** count-in is disabled or the transport has reached its start position
- **WHEN** a live MIDI note-on is received
- **THEN** it is rendered at the same sample offset as an equivalent note during normal playback
