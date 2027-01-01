# Spec Delta

## ADDED Requirements

### Requirement: Headless instrument note-event delivery is deterministic
The system SHALL provide deterministic headless note-event delivery that proves channel scheduling converts to hosted plugin NoteOn and NoteOff events without requiring a third-party instrument.

#### Scenario: Note event reaches a fake CLAP instrument
- **WHEN** a channel instrument receives a scheduled NoteOn and NoteOff through the plugin-host boundary
- **THEN** a fake or test plugin observes the expected pitch, velocity, sample offsets, channel-derived routing, and NoteOff timing

#### Scenario: Plugin boundary has no installed third-party dependency
- **WHEN** plugin-host tests run in CI
- **THEN** deterministic fake CLAP, test-host, or builtin test-plugin coverage proves event conversion and output independently of Chopper or other installed plugins
