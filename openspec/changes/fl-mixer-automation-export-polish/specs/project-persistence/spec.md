## ADDED Requirements

### Requirement: Non-blocking native OS Save and Open dialogs for project files
The system SHALL launch a non-blocking native OS Save Project dialog (`.leeos`) when the user executes `:w!` or executes `:w` while no current project path is set, and SHALL launch a non-blocking native OS Open Project dialog (`.leeos`) when the user executes `:e` (with no path) or `:e!`. Explicit path forms (`:w <path>` and `:e <path>`) and `:w` when a current project path is already set SHALL continue executing directly without opening a dialog.

#### Scenario: Saving an untitled project and opening a project via OS dialogs
- **WHEN** a new untitled project has no current project path and the user runs `:w`, confirms `/tmp/beat.leeos` in the Save dialog, and later runs `:e` and confirms `/tmp/other.leeos` in the Open dialog
- **THEN** `:w` saves to `/tmp/beat.leeos` and updates the current project path, a subsequent `:w` overwrites `/tmp/beat.leeos` directly without a dialog, `:w!` opens the Save As dialog again, and `:e` loads `/tmp/other.leeos` cleanly upon confirmation
