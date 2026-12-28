# Spec Delta

## ADDED Requirements

### Requirement: Schema v2 persistence for multi-pattern banks, Playlist, Stretch, and parallel sends
The system SHALL extend `.leeos` JSON persistence (`schemaVersion: 2`) and `UndoStack` snapshots to save and restore multi-pattern banks, Playlist tracks and clips (Pattern, Audio with Stretch settings, and Automation breakpoints), and weighted pre/post/sidechain mixer edges while remaining backward-compatible with `schemaVersion: 1` project files.

#### Scenario: Saving and reloading a full Phase 3 Song arrangement
- **WHEN** a user saves a multi-pattern Song containing stretched Audio clips, Automation clips, and parallel sends via `:w song.leeos` and reloads it via `:e song.leeos`
- **THEN** all patterns, Playlist clips, Stretch ratios/pitches, automation breakpoints, and mixer sends restore faithfully and render bit-identical audio (`< -120 dBFS` null residual)

#### Scenario: Loading an existing Phase 2 schemaVersion 1 project file
- **WHEN** a user loads a `schemaVersion: 1` `.leeos` file created in Phase 2
- **THEN** the serializer migrates its single pattern into Pattern 1 and its mixer edges into standard 0 dB post-fader edges with zero data loss
