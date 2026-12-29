# Spec Delta

## ADDED Requirements

### Requirement: Context-aware floating Sample Picker for Playlist
The system SHALL target the active Playlist cursor `(playlistTrack, playlistTick)` when `gf` or `:pick` is opened while the Playlist pane is focused, inserting Audio clips routed to `Master` (`0`) instead of overwriting a Channel Rack slot.

#### Scenario: Opening Sample Picker from focused Playlist
- **WHEN** the Playlist pane is focused at Track 3, Bar 2 and the user presses `gf` (or runs `:pick`)
- **THEN** the floating Sample Picker opens with header chip `-> Playlist Trk 3 · Bar 2`, `Enter` inserts an Audio clip at Track 3 Bar 2 and closes, `Ctrl+Enter` inserts and advances to the next track while staying open, and `Shift+Enter` inserts on the next track and closes

#### Scenario: Opening native OS picker from Playlist target
- **WHEN** the user presses `Ctrl+o` inside the Playlist-targeted Sample Picker or runs `:pick os` while Playlist is focused and selects a valid audio file
- **THEN** the chosen file is added asynchronously as an Audio clip at the active Playlist cursor routed to `Master` (`0`), and canceling leaves Playlist clips unchanged and restores focus

### Requirement: Internal Browser drag-and-drop initiation
The system SHALL allow dragging supported audio files from the docked Browser pane into the Playlist or Channel Rack without breaking single-click Browser activation.

#### Scenario: Dragging a sample from Browser to Playlist
- **WHEN** the user drags a sample row from the Browser pane beyond the drag threshold and drops it over the Playlist grid
- **THEN** an Audio clip is placed at the hovered track and snapped tick without triggering Channel Rack single-click loading

#### Scenario: Clicking a sample in Browser without dragging
- **WHEN** the user clicks a sample row in the Browser pane and releases without dragging past the threshold
- **THEN** the existing single-click activation behavior loads the sample onto the focused channel
