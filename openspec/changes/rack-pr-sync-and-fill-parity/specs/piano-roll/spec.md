# Spec Delta

## ADDED Requirements

### Requirement: Step hits rendered as Piano Roll notes
The system SHALL render a channel's active step hits in its Piano Roll as minimum-length, visually muted notes at pitch 60, positioned at tick `step * 240` for each active step. Step-notes SHALL be visually distinct from authored Piano Roll notes.

#### Scenario: Steps visible when opening the Piano Roll
- **WHEN** a channel has steps active on steps 1 and 3 (1-based) in the active pattern and the user opens its Piano Roll
- **THEN** muted minimum-length notes appear at pitch 60 at the corresponding step ticks alongside any authored notes

### Requirement: Step-notes editable with Piano Roll note precedence
The system SHALL allow toggling a step-note from the Piano Roll via the same single-note gestures (Enter / click): when no authored note occupies the cursor, acting on a step-note toggles that step; when an authored note occupies the cursor, the gesture acts on the authored note first and leaves the step unchanged. Visual-mode operators (yank, delete, transpose, quantize, resize) SHALL apply to authored notes only and SHALL NOT alter step-notes.

#### Scenario: Toggling a step from the Piano Roll
- **WHEN** the cursor is on a step-note tick/pitch 60 with no authored note there and the user presses Enter
- **THEN** that step turns off in both the Piano Roll and the Channel Rack, undoable as a step edit

#### Scenario: Visual delete ignores step-notes
- **WHEN** the user selects a range containing step-notes and authored notes in Visual mode and presses `d`
- **THEN** authored notes in the range are deleted and step hits in the range remain active

### Requirement: Clearing all Piano Roll notes on a channel
The system SHALL provide `:clearpr [<ch>]` (focused channel when omitted) to remove all Piano Roll notes and slides on a channel in the active pattern. Step-sequence data SHALL be untouched. The operation SHALL be undoable.

#### Scenario: Clearing a channel's notes but keeping its steps
- **WHEN** the user runs `:clearpr 3` on a channel with notes, slides, and active steps
- **THEN** Channel 3's Piano Roll is empty, its steps remain active and audible, and `u` restores the notes
