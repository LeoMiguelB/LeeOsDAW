# Spec Delta

## ADDED Requirements

### Requirement: Drag-and-drop audio files onto Channel Rack rows
The system SHALL accept external OS and internal Browser audio file drops onto the Channel Rack, replacing the sample asynchronously when dropped on an existing row and creating new channel(s) named from the file stem when dropped below the last row.

#### Scenario: Dropping an audio file onto an existing channel row
- **WHEN** a supported audio file is dropped onto Channel 2 in the Channel Rack
- **THEN** the file loads asynchronously into Channel 2 without blocking playback, leaving other channels unchanged

#### Scenario: Dropping audio files below existing channel rows
- **WHEN** two supported audio files are dropped below the last existing channel row
- **THEN** up to two new channels named after each file stem are appended (within the 32-channel limit) and each sample loads asynchronously into its new channel
