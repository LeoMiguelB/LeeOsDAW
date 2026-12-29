# Spec Delta

## ADDED Requirements

### Requirement: Resizable docked panes via keyboard and mouse splitters
The system SHALL allow users to resize docked workspace pane splits using keyboard shortcuts (`Ctrl-w <` / `>` for horizontal width, `Ctrl-w +` / `-` for vertical height, and `Ctrl-w =` to equalize splits) and draggable mouse splitter bars between adjacent panes. Split ratios SHALL clamp to safe minimum bounds so no visible pane collapses or becomes unreachable.

#### Scenario: Resizing pane width and height via keyboard and equalizing
- **WHEN** the user presses `Ctrl-w >` repeatedly to widen the left pane stack and later presses `Ctrl-w =`
- **THEN** the horizontal split adjusts within clamped bounds, repainting both panes cleanly, and `Ctrl-w =` resets all split ratios to their balanced defaults

#### Scenario: Dragging a splitter divider with the mouse
- **WHEN** the user drags the divider between the Channel Rack / Mixer or between vertically stacked left panes
- **THEN** the adjacent panes resize smoothly in real time without collapsing below minimum dimensions

### Requirement: Start and end jump motions across all panes
The system SHALL bind `0` (when no pending numeric count is active) and `^` to jump to the start of the current axis, and `$` to jump to the end of the current axis, in both `NORMAL` and `VISUAL` modes across all five panes (`ChannelRack`, `PianoRoll`, `Playlist`, `Mixer`, `Browser`). In `VISUAL` mode, jumping SHALL extend the active selection endpoint to the destination.

#### Scenario: Jumping to pattern end and back to start in Normal and Visual modes
- **WHEN** the user presses `$` in the Channel Rack (16 steps) or Mixer (`Master` + 16 inserts)
- **THEN** the cursor jumps to step `15` (last step) or `Ins 16`, and pressing `0` or `^` jumps back to step `0` or `Master`; in `VISUAL` mode the selection extends cleanly to include that endpoint

#### Scenario: Counting digits containing zero still accumulate counts
- **WHEN** the user presses `1` followed by `0` and `l` in Normal mode
- **THEN** `0` extends the pending count to `10` rather than jumping to step `0`

### Requirement: Ergonomic transport, snap, rename, and step-view bindings
The system SHALL expose `:snap [pr|pl] <val>` and `gs` (cycle active pane snap), `:rename [ch] <name>` and `R` (prefill rename Command Bar for focused channel), `:stepview` / `gv` (toggle Channel Rack mini-preview vs. step buttons), `Space` (Play/Stop with rewind to tick `0`), and `Ctrl+Space` (Play/Pause in place). The Transport Bar SHALL display the active snap value and provide both Stop and Pause controls.

#### Scenario: Controlling playback and snap from keyboard and Transport Bar
- **WHEN** the user starts playback with `Space`, pauses with `Ctrl+Space`, resumes with `Ctrl+Space`, and stops with `Space`
- **THEN** Pause preserves the playhead position across resume, Stop rewinds telemetry to `1:1:1` and sends All Notes Off, and the Transport Bar displays the active grid snap resolution
