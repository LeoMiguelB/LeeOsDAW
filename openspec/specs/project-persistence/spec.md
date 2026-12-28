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

### Requirement: Schema v2 persistence for multi-pattern banks, Playlist, Stretch, and parallel sends
The system SHALL extend `.leeos` JSON persistence (`schemaVersion: 2`) and `UndoStack` snapshots to save and restore multi-pattern banks, Playlist tracks and clips (Pattern, Audio with Stretch settings, and Automation breakpoints), and weighted pre/post/sidechain mixer edges while remaining backward-compatible with `schemaVersion: 1` project files.

#### Scenario: Saving and reloading a full Phase 3 Song arrangement
- **WHEN** a user saves a multi-pattern Song containing stretched Audio clips, Automation clips, and parallel sends via `:w song.leeos` and reloads it via `:e song.leeos`
- **THEN** all patterns, Playlist clips, Stretch ratios/pitches, automation breakpoints, and mixer sends restore faithfully and render bit-identical audio (`< -120 dBFS` null residual)

#### Scenario: Loading an existing Phase 2 schemaVersion 1 project file
- **WHEN** a user loads a `schemaVersion: 1` `.leeos` file created in Phase 2
- **THEN** the serializer migrates its single pattern into Pattern 1 and its mixer edges into standard 0 dB post-fader edges with zero data loss
