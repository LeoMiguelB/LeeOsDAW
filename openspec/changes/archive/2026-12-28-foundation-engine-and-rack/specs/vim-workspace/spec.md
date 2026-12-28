# Spec Delta

## Purpose

Provides a docked, single-window tiled workspace controlled via modal Vim motions, operators, counts, and commands while maintaining full mouse click-in parity and live statusline feedback.

## ADDED Requirements

### Requirement: Docked split-pane workspace navigation
The system SHALL organize primary DAW views (Transport Bar, Channel Rack, Mixer/Inspector Pane, and Statusline) into docked panes within a single application window with keyboard pane-focus switching.

#### Scenario: Switching focus between docked panes with keyboard motions
- **WHEN** the user triggers a directional pane-switch command (such as `Ctrl-w` followed by `h`, `j`, `k`, or `l`)
- **THEN** active keyboard focus moves immediately to the adjacent docked pane and visually highlights the newly focused pane border without opening floating windows

### Requirement: Modal Vim input state machine
The system SHALL enforce distinct input modes—including Normal, Step/Insert, Play (QWERTY-Jam), Visual Selection, and Command (`:`)—so navigation motions, editing operators, and live computer-keyboard note playing never collide.

#### Scenario: Executing counted grid motions and step edits in Normal mode
- **WHEN** the workspace is in Normal mode inside the Channel Rack and the user enters directional motions with optional numeric counts (such as `4l` or `2j`) followed by a step toggle action
- **THEN** the grid cursor advances by the exact step or channel count and toggles the targeted step without triggering QWERTY piano notes

#### Scenario: Jamming notes in Play mode and returning to Normal mode
- **WHEN** the user enters Play mode, presses computer keyboard note keys, and then presses `Escape`
- **THEN** letter keys trigger live pitched notes on the focused channel while in Play mode, and pressing `Escape` immediately restores Normal mode navigation

#### Scenario: Executing ex-style commands from the command bar
- **WHEN** the user presses `:` in Normal mode, types a structured command (such as setting project BPM or loading a sample), and presses `Enter`
- **THEN** the system executes the command, updates engine/project state, and returns focus to Normal mode

### Requirement: Visual selection and yank/paste operators on step grids
The system SHALL allow users to select ranges of steps in Visual mode and apply delete, yank (copy), and counted paste operators across steps and channels.

#### Scenario: Yanking and repeating a 4-step drum pattern
- **WHEN** the user selects 4 steps in Visual mode, yanks them, moves the cursor, and executes a counted paste (such as `3p`)
- **THEN** the copied 4-step pattern is pasted three consecutive times starting at the cursor position

### Requirement: Full mouse click-in parity
The system SHALL allow all transport controls, channel rack steps, channel parameters, and mixer faders/buttons to be operated directly via mouse clicks and drags regardless of the current Vim mode.

#### Scenario: Clicking steps and faders with a mouse
- **WHEN** a user clicks step buttons in the Channel Rack or drags a fader in the Mixer using a mouse
- **THEN** the step toggles or the fader adjusts smoothly and updates the focused pane/cursor state coherently

#### Scenario: Command-pipeline equivalence between mouse and Vim input
- **WHEN** a user performs an edit via mouse interaction versus the equivalent modal Vim motion or command on the same initial project state
- **THEN** both interactions dispatch through the identical project command mutation pipeline and produce identical model and audio-engine state transitions

### Requirement: Persistent modal statusline
The system SHALL display a persistent bottom statusline showing the active Vim mode, focused pane, cursor coordinates, pending key count/operator buffer, and live MIDI/audio engine status.

#### Scenario: Statusline feedback during multi-key motion entry
- **WHEN** the user switches modes or types a numeric count prefix in Normal mode
- **THEN** the statusline immediately reflects the current mode badge and pending key sequence
