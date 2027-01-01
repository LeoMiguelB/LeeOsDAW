# Spec Delta

## ADDED Requirements

### Requirement: Authored instrument-note output is verified through mixer routing
The system SHALL support deterministic headless engine tests that observe authored-note plugin events and verify their plugin-generated audio survives Channel Rack and Mixer routing.

#### Scenario: Pattern mode instrument event and output diverge
- **WHEN** an authored Pattern note is scheduled but not delivered to the channel instrument
- **THEN** the deterministic test fails even if unrelated step or audio-clip output is audible

#### Scenario: Song mode pattern event and output differ from Pattern mode
- **WHEN** the same Pattern is played as a Playlist Pattern clip
- **THEN** the test observes equivalent plugin event details plus timeline offset, and verifies audible routed output without relying on an independent Audio clip
