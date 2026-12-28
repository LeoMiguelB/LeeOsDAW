# Spec Delta

## ADDED Requirements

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
