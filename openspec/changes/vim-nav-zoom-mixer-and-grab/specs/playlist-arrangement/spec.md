# playlist-arrangement Delta Specification

## MODIFIED Requirements

### Requirement: Playlist modal Vim and mouse parity
The system SHALL allow users to navigate tracks and bars, zoom down to sub-bar detail, place/slice/trim/stretch/move/mute/delete clips, and apply Visual selection yank/paste/delete operators in the Playlist using either modal Vim keystrokes (including interactive `PlaylistGrab` mode) or mouse clicks/drags through the same command pipeline.

#### Scenario: Yanking and repeating a 4-bar arrangement section
- **WHEN** the user selects clips across tracks in Playlist Visual mode, yanks them, moves the cursor forward 4 bars, and executes a counted paste (`2p`)
- **THEN** all selected Pattern, Audio, and Automation clips duplicate at exact 960 PPQN offsets matching equivalent mouse duplication

#### Scenario: Right-edge dragging a clip at fine snap divisions
- **WHEN** Playlist snap is set to `1/32` (`120` ticks) or `none` and the user drags a clip's right edge with the mouse
- **THEN** the resulting clip duration respects the active fine snap division (down to the micro-step floor) rather than clamping to a 1/16th (`240`-tick) minimum

## ADDED Requirements

### Requirement: Extended Playlist zoom levels and sub-bar grid rendering
The system SHALL support Playlist horizontal zoom levels of `{1, 2, 4, 8, 16, 32}` visible bars and SHALL render sub-bar snap grid lines cleanly at fine divisions (including `1/32` and `none`) whenever pixel spacing remains legible.

#### Scenario: Zooming Playlist down to 1 bar and rendering fine grid lines
- **WHEN** the user zooms the Playlist in to `2` bars or `1` bar with snap set to `1/32` or `none`
- **THEN** the viewport displays `2` or `1` visible bars with distinct bar and sub-bar grid lines without visual clutter or overlap

### Requirement: Stopped-only playhead seek on Playlist clip slice
The system SHALL move the transport playhead to the cut tick whenever `S` successfully slices a Playlist clip while transport is stopped, and SHALL leave the playhead undisturbed when slicing during active playback.

#### Scenario: Slicing a clip while transport is stopped
- **WHEN** transport is stopped and the user presses `S` on a Playlist clip at a valid interior tick
- **THEN** the clip splits into left and right clips and the playhead seeks immediately to the cut tick so `Ctrl+Space` auditions from the cut point

#### Scenario: Slicing a clip while transport is playing
- **WHEN** transport is actively playing and the user presses `S` on a Playlist clip at a valid interior tick
- **THEN** the clip splits cleanly without moving the live playhead or causing a playback jump

### Requirement: Interactive Vim Playlist Grab mode for move, resize, and stretch
The system SHALL provide an interactive `PlaylistGrab` mode entered from Playlist Normal mode via `t` (Grab-Stretch Audio clip right edge), `r` (Grab-Resize right edge; pressing `T` inside Grab flips Trim and Stretch live on Audio clips), and `M` (Grab-Move clip across tracks and timeline), supporting live Vim motions, mid-grab snap switching, single-step atomic undo commit on `Enter`, and clean rollback on `Esc`.

#### Scenario: Grab-stretching an Audio clip with live motions and atomic undo
- **WHEN** the Playlist cursor is on an Audio clip and the user presses `t`, executes Vim motions (such as `L`, `2l`, or `gs` followed by `l`), and presses `Enter`
- **THEN** the Audio clip stretches live on every motion with a live statusline readout, commits as a single atomic undo entry on `Enter`, and a single `u` restores the pre-grab clip duration and stretch ratio

#### Scenario: Cancelling a Playlist Grab without polluting undo or redo history
- **WHEN** the user enters `PlaylistGrab` via `t`, `r`, or `M`, moves or resizes/stretches the clip with multiple Vim motions, and presses `Escape`
- **THEN** the clip and Playlist cursor revert immediately to their exact pre-grab state, the workspace returns to Normal mode, and neither the undo stack nor the redo stack is modified

#### Scenario: Toggling between Trim and Stretch live inside Grab-Resize
- **WHEN** the user enters `PlaylistGrab` via `r` on an Audio clip and presses `T` during the grab
- **THEN** the active grab operation switches between `ResizeEnd` (trim) and `StretchEnd` (time-stretch) live without leaving `PlaylistGrab` mode
