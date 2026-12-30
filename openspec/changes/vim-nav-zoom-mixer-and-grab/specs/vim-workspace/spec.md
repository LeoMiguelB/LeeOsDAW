# vim-workspace Delta Specification

## MODIFIED Requirements

### Requirement: Modal Vim input state machine
The system SHALL enforce distinct input modes—including Normal, Step/Insert, Play (QWERTY-Jam), Visual Selection, Playlist Grab, and Command (`:`)—so navigation motions, editing operators, interactive clip grabbing, and live computer-keyboard note playing never collide.

#### Scenario: Executing counted grid motions and step edits in Normal mode
- **WHEN** the workspace is in Normal mode inside the Channel Rack and the user enters directional motions with optional numeric counts (such as `4l` or `2j`) followed by a step toggle action
- **THEN** the grid cursor advances by the exact step or channel count and toggles the targeted step without triggering QWERTY piano notes

#### Scenario: Jamming notes in Play mode and returning to Normal mode
- **WHEN** the user enters Play mode, presses computer keyboard note keys, and then presses `Escape`
- **THEN** letter keys trigger live pitched notes on the focused channel while in Play mode, and pressing `Escape` immediately restores Normal mode navigation

#### Scenario: Executing ex-style commands from the command bar
- **WHEN** the user presses `:` in Normal mode, types a structured command (such as setting project BPM or loading a sample), and presses `Enter`
- **THEN** the system executes the command, updates engine/project state, and returns focus to Normal mode

#### Scenario: Using g-prefix commands inside Visual mode
- **WHEN** the workspace is in Visual mode and the user presses `gs` to cycle grid snap or `gg` to jump to the top of the active pane
- **THEN** the system stays in Visual mode, executes the snap change or top jump, and extends the active Visual selection endpoint to the updated cursor position

### Requirement: Persistent modal statusline
The system SHALL display a persistent bottom statusline showing the active Vim mode (including a distinct `GRAB` badge during Playlist Grab mode), focused pane, cursor coordinates, pending key count/operator buffer (including pending `z` prefix), live grab readout, and MIDI/audio engine status.

#### Scenario: Statusline feedback during multi-key motion entry
- **WHEN** the user switches modes or types a numeric count or operator prefix (`Ctrl-w`, `g`, `[`, `]`, or `z`) in Normal or Visual mode
- **THEN** the statusline immediately reflects the current mode badge and pending key sequence

#### Scenario: Statusline feedback during Playlist Grab mode
- **WHEN** the user is actively stretching, resizing, or moving a Playlist clip in `PlaylistGrab` mode
- **THEN** the statusline displays the `GRAB` mode badge alongside a live readout of the operation (such as `[GRAB STRETCH 1.25x · 2.0b]` or `[GRAB MOVE Trk N · Bar B]`)

## ADDED Requirements

### Requirement: Snap-change cursor re-snapping on timeline panes
The system SHALL re-snap the active timeline cursor to the nearest grid boundary whenever grid snap is changed via `gs` or `:snap` to any non-`None` division, and SHALL preserve the exact cursor tick when switching to `GridSnap::None`.

#### Scenario: Re-snapping an off-grid cursor when switching to a coarser snap
- **WHEN** the Playlist or Piano Roll cursor is at an off-grid tick and the user switches grid snap to a division `S` (such as `1/4` or `bar`) via `gs` or `:snap`
- **THEN** the cursor tick rounds to the nearest grid line `((tick + S/2) / S) * S`, clamps within valid timeline bounds, and updates the active Visual selection endpoint if Visual mode is active

#### Scenario: Preserving exact cursor tick when switching to free snap
- **WHEN** the user switches grid snap to `GridSnap::None` via `gs` or `:snap none`
- **THEN** the active timeline cursor retains its exact unrounded tick position

### Requirement: Universal keyboard viewport zoom bindings
The system SHALL provide Vim `z`-prefix zoom commands (`zi` zoom in, `zo` zoom out, `z0` reset default zoom, `zf` fit song or pattern, `zz` center viewport on cursor) and universal modifier shortcuts (`Ctrl-=` / `Ctrl-+` zoom in, `Ctrl--` zoom out, `Ctrl-0` reset default zoom) on zoomable timeline panes.

#### Scenario: Zooming and centering with z-prefix commands
- **WHEN** a timeline pane (Playlist or Piano Roll) is focused and the user enters `zi`, `zo`, `z0`, `zf`, or `zz`
- **THEN** the pending `z` prefix is displayed in the statusline before completion and the focused pane's viewport immediately zooms in, zooms out, resets to default zoom, fits the active song or pattern range, or centers on the current cursor

#### Scenario: Zooming with Ctrl-equals, Ctrl-minus, and Ctrl-zero
- **WHEN** a timeline pane is focused and the user presses `Ctrl-=` (or `Ctrl-+`), `Ctrl--`, or `Ctrl-0`
- **THEN** the focused pane's viewport zooms in, zooms out, or resets to its default zoom level immediately without modifying project state or undo history

### Requirement: Coarse mid-tier and half-page jumps across all panes
The system SHALL support counted `H` / `L` horizontal mid-tier jumps and counted `Ctrl-d` / `Ctrl-u` vertical or level jumps across docked panes and the Sample Picker in both Normal and Visual modes.

#### Scenario: Stepping by fixed mid-tier horizontal divisions with H and L
- **WHEN** the user presses `H` or `L` (with an optional count `N`) in Normal or Visual mode
- **THEN** the cursor moves by `±N` bars (`3840` ticks) in the Playlist, `±N` beats (`960` ticks) in the Piano Roll, or `±16*N` steps (1 bar) in the Channel Rack, updating any active Visual selection endpoint

#### Scenario: Navigating by half-page or coarse increment with Ctrl-d and Ctrl-u
- **WHEN** the user presses `Ctrl-d` or `Ctrl-u` (with an optional count `N`)
- **THEN** the cursor jumps by `±12*N` semitones (octaves) in the Piano Roll, half a visible page down/up in the Browser, Sample Picker (both Fuzzy and Tree modes), and Channel Rack, or nudges the focused Mixer fader by `±6.0 * N dB`

### Requirement: Mixer counted motions and extreme level/pan shortcuts
The system SHALL allow Vim numeric counts to accumulate unobstructed in the Mixer pane by binding direct FX slot selection to `g1`–`g8`, and SHALL provide dedicated Normal-mode shortcuts for coarse fader adjustment, fader unity reset, `-inf` drop, coarse panning, and center pan reset.

#### Scenario: Using numeric counts and g1-g8 FX slot selection in the Mixer
- **WHEN** the Mixer pane is focused in Normal mode and the user enters `20j`, `12k`, `20]]`, or `g3`
- **THEN** `20j` / `12k` / `20]]` apply the exact numeric count (`20` or `12`) to the fader or pan motion without hijacking the digit as an FX slot index, while `g3` selects FX slot 3

#### Scenario: Applying extreme level and pan shortcuts in the Mixer
- **WHEN** the Mixer pane is focused in Normal mode and the user presses `Ctrl-u` / `Ctrl-d`, `r`, `M`, `<` / `>`, or `C`
- **THEN** `Ctrl-u` / `Ctrl-d` nudges the strip fader by `±6.0 dB`, `r` resets the fader to `0.0 dB`, `M` drops the fader to `-60.0 dB` (`-inf`), `<` / `>` nudges pan by `±0.25` (counted), and `C` resets pan to `0.0` (Center)
