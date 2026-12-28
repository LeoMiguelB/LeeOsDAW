# vim-workspace Specification

## Purpose

Provides a docked, single-window tiled workspace controlled via modal Vim motions, operators, counts, and commands while maintaining full mouse click-in parity and live statusline feedback.

## Requirements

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

### Requirement: Multi-pane docking with Piano Roll, Browser, and Fuzzy Palette overlay
The system SHALL extend the single-window tiled workspace with toggleable/docked Piano Roll and Sample/Plugin Browser panes reachable via `Ctrl-w` directional focus and Ex commands, plus a modal `/` fuzzy search overlay that captures input without leaking keys to underlying panes.

#### Scenario: Switching between Channel Rack, Piano Roll, Browser, and Mixer via keyboard
- **WHEN** the user opens the Piano Roll for the focused channel or toggles the Browser pane and navigates with `Ctrl-w` motions
- **THEN** focus highlights the active docked pane cleanly without spawning unmanaged floating tool windows

### Requirement: Undo/Redo and plugin GUI focus-escape bindings
The system SHALL bind `u` and `Ctrl-r` in Normal mode to project undo and redo, and `[go]` (or `g o`) on a hosted plugin slot to pop out its native GUI with guaranteed focus-escape back to the DAW workspace.

#### Scenario: Escaping focus from a pop-out plugin window back to Normal mode
- **WHEN** a third-party plugin GUI window has focus and the user presses the focus-escape binding or closes the pop-out window
- **THEN** keyboard focus returns immediately to the main DAW workspace in Normal mode

### Requirement: Docked Playlist pane and Pattern/Song transport toggle
The system SHALL provide a toggleable docked Playlist arrangement pane (`ga` / `:playlist`) reachable via `Ctrl-w` navigation, plus a Pattern vs. Song transport mode indicator and toggle (`Ctrl-t` / `:mode pat|song`) in the Transport Bar and Statusline.

#### Scenario: Opening the Playlist and switching to Song mode
- **WHEN** the user presses `ga` in Normal mode and toggles Song mode with `Ctrl-t` (or `:mode song`)
- **THEN** the docked Playlist pane opens and receives keyboard focus, the Transport Bar displays `SONG`, and pressing `Space` plays the full arrangement timeline

### Requirement: Phase 3 arrangement, stretch, send, recording, and export Ex-commands
The system SHALL parse and execute Ex-commands for multi-pattern switching (`:pat <n>`), transport mode (`:mode pat|song`), Playlist clips (`:clip`, `:auto`), Stretch settings (`:stretch`), parallel sends and sidechain (`:send`, `:sidechain`), armed recording (`:arm`, `:rec`), and offline WAV bounce (`:export <path> [32f|16b]`).

#### Scenario: Exporting and configuring sends from the Command Bar
- **WHEN** the user runs `:send ins1 ins5 -6 post` followed by `:export /tmp/track.wav 32f`
- **THEN** the system updates the mixer DAG with the parallel send, bounces the track offline to a valid 32-bit float WAV file, and reports completion in the statusline
