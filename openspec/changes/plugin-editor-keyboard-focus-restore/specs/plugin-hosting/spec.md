# Spec Delta

## MODIFIED Requirements

### Requirement: Pop-out native plugin GUI with focus escape
The system SHALL open a hosted plugin's native editor GUI in a pop-out window on demand (`[go]`) and provide reliable ways to return keyboard control to the main DAW workspace.

#### Scenario: Opening and dismissing a plugin GUI back to the workspace
- **WHEN** the user triggers the pop-out GUI action on a hosted plugin and later presses the focus-escape shortcut or closes the plugin window
- **THEN** the plugin editor opens cleanly when supported (or falls back to headless parameter controls when a plugin has no GUI) and keyboard focus returns reliably to the DAW in Normal mode

#### Scenario: Returning to the main window while a plugin editor stays open
- **GIVEN** a plugin editor window is open and owns keyboard focus
- **WHEN** the user clicks a pane in the main DAW window
- **THEN** keyboard focus returns to the DAW workspace without closing the editor or changing the active input mode
