# Spec Delta: project-persistence

## MODIFIED Requirements

### Requirement: Schema v2 persistence for multi-pattern banks, Playlist, Stretch, and parallel sends
The system SHALL extend `.leeos` JSON persistence (`schemaVersion: 2`) and `UndoStack` snapshots to save and restore multi-pattern banks, Playlist tracks and clips (Pattern, Audio with Stretch and stereo pan settings, and Automation breakpoints), `AudioClip` channel kind and audio-clip linkage metadata, and weighted pre/post/sidechain mixer edges while remaining backward-compatible with existing `schemaVersion: 1` and earlier `schemaVersion: 2` project files.

#### Scenario: Saving and reloading a full Phase 3 Song arrangement
- **WHEN** a user saves a multi-pattern Song containing stretched Audio clips with stereo pan, synced `[AUDIO]` Channel Rack rows, Automation clips, and parallel sends via `:w song.leeos` and reloads it via `:e song.leeos`
- **THEN** all patterns, synced `[AUDIO]` channels, Playlist clips, Stretch ratios/pitches, pan values, automation breakpoints, and mixer sends restore faithfully and render bit-identical audio (`< -120 dBFS` null residual)

#### Scenario: Loading an existing Phase 2 schemaVersion 1 project file
- **WHEN** a user loads a `schemaVersion: 1` `.leeos` file created in Phase 2
- **THEN** the serializer migrates its single pattern into Pattern 1, defaults omitted channel kinds from existing instrument/sampler fields, defaults clip `pan` to `0.0`, and migrates mixer edges into standard 0 dB post-fader edges with zero data loss

#### Scenario: Loading an earlier schemaVersion 2 project file without Audio Clip channel metadata
- **WHEN** a user loads a pre-existing `schemaVersion: 2` `.leeos` file that omits `kind`, `linkedAudioSamplePath`, or clip `pan` fields
- **THEN** the serializer defaults omitted channel kinds from existing instrument/sampler fields, defaults clip `pan` to `0.0`, and restores the project with zero data loss
