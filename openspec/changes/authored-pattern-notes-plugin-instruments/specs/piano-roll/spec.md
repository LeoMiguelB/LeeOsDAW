# Spec Delta

## ADDED Requirements

### Requirement: Authored Pattern notes reach channel instrument plugins
The system SHALL deliver authored Piano Roll notes to a Channel Rack channel's instrument plugin in Pattern mode with preserved channel, pitch, velocity, sample offset, and NoteOff timing.

#### Scenario: Pattern note crosses an audio callback boundary
- **WHEN** a Pattern contains an authored note whose NoteOn or NoteOff falls within an audio callback block
- **THEN** the engine delivers that event to the channel instrument at the exact sample offset and emits the matching plugin audio through the channel mixer route

#### Scenario: Pattern note uses a hosted instrument
- **WHEN** a channel hosts an instrument plugin and Pattern playback reaches an authored note
- **THEN** the plugin receives a NoteOn with the authored pitch and velocity, followed by the authored or loop-clamped NoteOff at the preserved relative tick
