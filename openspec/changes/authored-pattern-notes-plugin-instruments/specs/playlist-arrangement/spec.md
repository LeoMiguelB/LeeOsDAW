# Spec Delta

## ADDED Requirements

### Requirement: Playlist Pattern clips preserve authored plugin note events
The system SHALL compile authored Pattern Piano Roll notes into Song-mode Playlist events with clip placement, pattern offset, duration, and loop boundaries applied while preserving channel, pitch, velocity, and relative timing.

#### Scenario: Pattern clip is placed in the Playlist
- **WHEN** a Pattern containing authored notes is placed in a Playlist Pattern clip
- **THEN** the instrument plugin receives equivalent NoteOn and NoteOff events at timeline offsets corresponding to clip placement and pattern-relative timing

#### Scenario: Pattern clip loops or reaches its clip boundary
- **WHEN** a Pattern clip loops or is trimmed by its Playlist duration
- **THEN** note events remain Pattern-relative and NoteOff events are placed before or at the clip boundary as required by clip duration and loop behavior
