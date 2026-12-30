# Spec Delta

## ADDED Requirements

### Requirement: Unified clear parity and Ex-command activity logging
The system SHALL clear a channel's entire unified note list on both `:clearpr [ch]` and `:fill [ch] clear` (undoable), expose `Clear Piano Roll (:clearpr)` in the `/` Selector Window and Channel Rack right-click menu with accurate focused-channel targeting, and log executed Ex commands (`INFO`, `"cmd"`), command parse errors (`WARN`, `"cmd"`), and clear edits (`INFO`, `"edit"`) off the audio thread.

#### Scenario: Clearing a channel from `:clearpr`, `/` palette, or right-click menu
- **WHEN** a channel has step-sequencer hits and melodic notes and the user runs `:clearpr`, selects `Clear Piano Roll (:clearpr)` in `/`, or clicks it in the Channel Rack context menu
- **THEN** all notes and derived step indicators on that focused channel are cleared in one undoable step, and an `INFO` `"edit"` log entry is recorded

#### Scenario: Logging Ex commands and parse errors
- **WHEN** the user executes a valid Ex command (e.g. `:clearpr`) or an invalid Ex command (e.g. `:cleapr`) in the Command Bar
- **THEN** `Logger` writes an `INFO` `"cmd"` entry for the executed command or a `WARN` `"cmd"` entry for the parse error off the real-time audio thread

## MODIFIED Requirements

### Requirement: 960 PPQN melodic note sequencing per channel
The system SHALL store all channel pattern events (both step-sequencer hits and melodic notes) in a single `PianoRollClip` per channel, supporting `isStepOneShot` notes that emit `NoteOn` only (full sample tail without `NoteOff`) and standard notes (`isStepOneShot == false`) that emit sample-accurate `NoteOn` and `NoteOff` events. Resizing a one-shot note converts it to a standard note (`isStepOneShot = false`).

#### Scenario: Playing back overlapping chords and varied note lengths
- **WHEN** a channel contains Piano Roll notes of differing pitches, start ticks, durations, and velocities and transport playback runs
- **THEN** the engine dispatches each Note On and Note Off event at its exact sub-buffer sample offset and wraps cleanly at the pattern loop boundary

#### Scenario: Channel with Piano Roll notes overrides legacy step grid
- **WHEN** a channel contains step hits or melodic notes in its unified `PianoRollClip`
- **THEN** playback for that channel evaluates its unified `PianoRollClip` schedule with zero duplicate legacy step-mask triggering

#### Scenario: Editing step hits as first-class Piano Roll notes
- **WHEN** the user toggles steps on a channel in the Channel Rack and opens the Piano Roll
- **THEN** those step hits appear as real editable notes at `C4` (`60`) that can be dragged, transposed, resized (converting `isStepOneShot` to `false`), or deleted via `x`, `v`+`d`, or `:clearpr` with zero double-triggering
