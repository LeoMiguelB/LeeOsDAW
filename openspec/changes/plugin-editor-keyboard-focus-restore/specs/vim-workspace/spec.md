# Spec Delta

## MODIFIED Requirements

### Requirement: Modal Vim input state machine
The system SHALL enforce distinct input modes—including Normal, Step/Insert, Play (QWERTY-Jam), Visual Selection, and Command (`:`)—so navigation motions, editing operators, and live computer-keyboard note playing never collide.

#### Scenario: Executing counted grid motions and step edits in Normal mode
- **WHEN** the user is in Normal mode inside the Channel Rack and enters directional motions with optional numeric counts (such as `4l` or `2j`) followed by a step toggle action
- **THEN** the grid cursor advances by the exact step or channel count and toggles the targeted step without triggering QWERTY piano notes

#### Scenario: Jamming notes in Play mode and returning to Normal mode
- **WHEN** the user enters Play mode, presses computer keyboard note keys, and then presses `Escape`
- **THEN** letter keys trigger live pitched notes on the focused channel while in Play mode, and pressing `Escape` immediately restores Normal mode navigation

#### Scenario: Jamming a plugin instrument after returning from its editor
- **GIVEN** a plugin editor is open and the user has restored keyboard focus by interacting with the main DAW window
- **WHEN** the user enters Play mode and presses a key mapped to a MIDI note
- **THEN** the live note is delivered to the selected channel's plugin instrument

#### Scenario: Executing ex-style commands from the command bar
- **WHEN** the user presses `:` in Normal mode, types a structured command (such as setting project BPM or loading a sample), and presses `Enter`
- **THEN** the system executes the command, updates engine/project state, and returns focus to Normal mode
