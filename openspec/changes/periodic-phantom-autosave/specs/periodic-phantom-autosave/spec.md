# Specification: Periodic Phantom Auto-Save

## ADDED Requirements

### Requirement: Non-Destructive Phantom Snapshots
The system SHALL write periodic auto-save snapshots as valid, deserializable `.leeos` JSON schema v2 files into a dedicated `autosaves/` directory under the application config directory, and SHALL NOT overwrite or modify `currentProjectPath_`.

#### Scenario: Saved project is dirty and interval elapses
- **WHEN** auto-save is enabled, the project has unsaved mutations since the last auto-save snapshot, recording and export are inactive, and `intervalSeconds` has elapsed
- **THEN** the system writes a timestamped `<project-stem>-<YYYYMMDD-HHMMSS>.leeos` file under `autosaves/` that round-trips cleanly through `ProjectSerializer::loadFromFile()`, and `currentProjectPath_` remains unchanged.

#### Scenario: Untitled project is dirty and interval elapses
- **WHEN** `currentProjectPath_` is empty, the project has mutations since the last auto-save snapshot, recording and export are inactive, and `intervalSeconds` has elapsed
- **THEN** the system writes a timestamped `untitled-<YYYYMMDD-HHMMSS>.leeos` file under `autosaves/` that can be loaded back via `ProjectSerializer::loadFromFile()`.

### Requirement: Dirty-Gated Writes
The system SHALL skip writing an auto-save snapshot when no project state mutation has occurred since the last successful auto-save (or clean load/manual save, per approved policy).

#### Scenario: No changes since last snapshot
- **WHEN** `intervalSeconds` has elapsed again with no mutations since the previous auto-save snapshot
- **THEN** no new file is written to `autosaves/`.

### Requirement: Recording and Export Deferral
The system SHALL defer auto-save writes while audio recording or offline song export is active, and SHALL perform all serialization and file I/O strictly off the real-time audio thread.

#### Scenario: Recording or export is active when interval elapses
- **WHEN** `intervalSeconds` has elapsed on a dirty project while `isRecording()` or `isExporting()` is true
- **THEN** no snapshot is written and the dirty state remains pending until recording/export finishes, after which the next eligible poll writes the snapshot.

### Requirement: Bounded Rolling Retention
The system SHALL enforce a bounded snapshot cap (default: `10` rolling `.leeos` snapshots) in `autosaves/`, pruning the oldest snapshots whenever the cap is exceeded.

#### Scenario: More than maxSnapshots files exist
- **WHEN** a new snapshot write brings the total number of `.leeos` files in `autosaves/` above `maxSnapshots`
- **THEN** the oldest `.leeos` files are deleted until exactly `maxSnapshots` remain.

### Requirement: Persistent User Configuration
Auto-save SHALL be enabled by default with a default interval of `60` seconds and a default retention cap of `10` snapshots, persisted in `<configDir>/autosave.json` alongside `paths.json`.

#### Scenario: Configuration persists across restarts
- **WHEN** the user runs `:autosave off`, `:autosave on`, or `:autosave interval <seconds>`
- **THEN** the updated configuration is written to `autosave.json` and restored when a new `AutoSaveController` / `ProjectState` loads that config file.

### Requirement: Ex-Command Control and Recovery Without Startup Popups
The system SHALL expose Ex-commands `:autosave`, `:autosave status`, `:autosave on`, `:autosave off`, `:autosave interval <seconds>`, `:autosave list`, and `:autosave recover [index]`, and SHALL NOT show any startup recovery modal popup when autosave files exist on launch.

#### Scenario: User inspects and recovers a snapshot
- **WHEN** autosave snapshots exist in `autosaves/` and the user launches LeeOsDAW
- **THEN** no startup popup is displayed, and the user can list snapshots via `:autosave list`, load one via `:autosave recover [index]` (1-based newest-first, defaulting to `1`), or open the file directly via `:e <path>` / the Open Project dialog.

#### Scenario: Invalid interval argument
- **WHEN** the user runs `:autosave interval <invalid>` with a non-integer or out-of-range value
- **THEN** the parser or handler rejects the command with a clear error message and leaves the persisted configuration unchanged.
