# Spec Delta

## ADDED Requirements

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
