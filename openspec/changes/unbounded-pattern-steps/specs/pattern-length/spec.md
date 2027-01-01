# Pattern Length Specification

## MODIFIED Requirements

### Requirement: Unbounded Pattern Length
The system SHALL allow pattern lengths of 1 or more steps without a fixed 64-step upper cap.

#### Scenario: Set pattern length above 64
- **WHEN** the user runs `:steps 128`
- **THEN** `ProjectState::patternLength()` becomes `128`, `TransportClock::patternSteps()` becomes `128`, and the compiled note schedule length is `128 * kTicksPerSixteenth`.

#### Scenario: Edit and query steps at index 64 and above
- **WHEN** a step is toggled or set at index `64` or higher within a long pattern
- **THEN** `PianoRollClip` stores the note at `step * kTicksPerSixteenth` and `ProjectState::stepAt(ch, step)` returns `true`.

#### Scenario: Save and load long patterns
- **WHEN** a project with a pattern length above 64 and notes at step indices `>= 64` is saved and reloaded via `ProjectSerializer`
- **THEN** the loaded project preserves the pattern length and all notes at step indices `>= 64`.
