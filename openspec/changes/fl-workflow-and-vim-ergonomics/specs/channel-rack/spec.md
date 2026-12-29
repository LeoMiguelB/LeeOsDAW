# Spec Delta

## ADDED Requirements

### Requirement: Renaming existing channels with undo support
The system SHALL allow users to rename any existing Channel Rack channel via `:rename <ch> <name>` (1-based channel index), `:rename <name>` (focused channel), or the Normal-mode `R` shortcut. Channel renames SHALL reject empty names, participate in Undo/Redo history, and persist across `.leeos` save/load.

#### Scenario: Renaming a channel by index and undoing
- **WHEN** the user renames Channel 1 from `Kick` to `Punch Kick` via `:rename 1 "Punch Kick"`
- **THEN** Channel 1 displays `Punch Kick`, saving and reloading preserves the name, and pressing `u` restores `Kick`

#### Scenario: Prefilling rename for the focused channel
- **WHEN** the user presses `R` in Normal mode while Channel 2 is focused
- **THEN** the workspace enters Command mode prefilled with `:rename 2 ` so typing a name and pressing `Enter` renames Channel 2

### Requirement: Automatic FL-style Piano Roll mini-preview on Channel Rack rows
The system SHALL automatically replace a Channel Rack row's discrete step-button grid with a compact, pitch-and-time-scaled Piano Roll mini-preview whenever that channel contains at least one Piano Roll note in the active pattern. Clicking the mini-preview or pressing `Enter` on that row SHALL open and focus that channel's Piano Roll, and `:stepview` / `gv` SHALL allow toggling back to the step-button grid.

#### Scenario: Row switches to mini-preview when Piano Roll notes exist
- **WHEN** a user adds one or more Piano Roll notes to Channel 3 in the active pattern
- **THEN** Channel 3's Channel Rack row displays pitch-scaled horizontal note bars spanning the pattern length along with a live playhead indicator instead of discrete step buttons

#### Scenario: Opening Piano Roll from a mini-preview row and toggling step view
- **WHEN** the user clicks a Channel Rack row's mini-preview or presses `Enter` on that row
- **THEN** the Piano Roll opens and receives keyboard focus for that channel, and running `:stepview` (or pressing `gv`) toggles the row back to its discrete step-button view
