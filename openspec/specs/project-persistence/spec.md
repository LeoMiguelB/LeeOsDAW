# project-persistence Specification

## Purpose

Provides non-destructive JSON project persistence, multi-level command undo/redo history, a fuzzy search palette for commands/plugins/parameters/samples, and a docked Sample & Plugin Browser pane.

## Requirements

### Requirement: Non-destructive JSON project save and load
The system SHALL serialize and restore complete project state—including tempo, pattern length, channels, step bitmasks, Piano Roll notes, non-destructive sample file paths, mixer DAG routing/controls, and hosted plugin descriptors/state blobs—using a versioned JSON project file via `:w [path]` and `:e <path>`.

#### Scenario: Saving and reloading a full project session
- **WHEN** a user configures channels, step patterns, Piano Roll notes, mixer routing, and hosted plugin parameters, saves to disk via `:w song.leeos`, and later loads it via `:e song.leeos`
- **THEN** all project parameters, notes, routing, and plugin states restore faithfully and produce identical audio output without modifying referenced audio sample files on disk

#### Scenario: Loading a corrupt or missing project file
- **WHEN** a user attempts to open a nonexistent or malformed project file via `:e`
- **THEN** the system preserves the currently active project state untouched and surfaces a clear error message in the statusline

### Requirement: Multi-level command undo and redo
The system SHALL record reversible project mutations onto an undo/redo history stack accessible via `u` (undo) and `Ctrl-r` (redo) in Normal mode, keeping UI state and the real-time audio engine synchronized on every undo or redo step.

#### Scenario: Undoing and redoing pattern and mixer edits
- **WHEN** the user toggles steps, edits Piano Roll notes, changes mixer routing, presses `u` repeatedly, and then presses `Ctrl-r`
- **THEN** each `u` reverts the previous mutation (recompiling the audio plan when routing changed) and each `Ctrl-r` reapplies it deterministically

### Requirement: Fuzzy search palette (`/`)
The system SHALL provide a `/` fuzzy search overlay that interactively filters and executes DAW actions, installed plugins, active plugin parameters, and indexed audio samples by subsequence matching.

#### Scenario: Finding and loading a plugin or tweaking a parameter via fuzzy search
- **WHEN** the user presses `/` in Normal mode, types a partial query (such as `sat` or `cut`), selects the top ranked match, and presses `Enter`
- **THEN** the DAW immediately executes the matched action, loads the matched plugin/sample onto the focused target, or focuses the matched parameter for adjustment and returns cleanly to Normal mode

### Requirement: Docked Sample and Plugin Browser pane
The system SHALL provide a docked browser pane listing user-configured sample folders and scanned plugins with keyboard (`j`/`k`, `Enter`, preview) and mouse navigation to audition samples and load them directly into channels or mixer inserts.

#### Scenario: Auditioning and loading a sample from the Browser pane
- **WHEN** the user navigates to a sample in the Browser pane, previews it, and confirms loading it onto the focused channel
- **THEN** the sample auditions cleanly without disturbing playback and loads asynchronously into the focused Channel Rack channel
