# playlist-arrangement Delta Specification

## ADDED Requirements

### Requirement: Playlist viewport scroll and horizontal zoom
The system SHALL maintain scrollable and zoomable viewport bounds in the Playlist across all 16 tracks (`1..16`) and up to 256 bars, supporting discrete horizontal zoom levels (`4`, `8`, `16`, and `32` visible bars), automatic viewport follow for the keyboard cursor, and mouse-wheel scroll/zoom (`Wheel` vertical, `Shift+Wheel` horizontal, `Ctrl+Wheel` zoom) plus keyboard viewport controls.

#### Scenario: Auto-following cursor to Track 12 and Bar 24
- **WHEN** the user navigates the Playlist cursor down to Track 12 and right to Bar 24 using keyboard motions (`j`/`l`, `G`, or `$`)
- **THEN** the Playlist viewport scrolls vertically and horizontally so Track 12 and Bar 24 remain visible, and all subsequent mouse clicks, external/Browser file drops, and clip drag-to-move interactions map accurately to the scrolled and zoomed grid coordinates

#### Scenario: Zooming horizontal bar span with mouse wheel
- **WHEN** the user scrolls `Ctrl+Wheel` over the Playlist grid
- **THEN** the visible bar span cycles cleanly within `{4, 8, 16, 32}` bars while clamping the viewport start bar within `[0, 256 - visibleBars]` and keeping grid lines, clips, visual selection, and playhead aligned

### Requirement: Playlist bar/beat ruler playhead seeking
The system SHALL render a clickable bar/beat timeline ruler at the top of the Playlist grid that seeks the transport playhead to the clicked tick position (snapped to the active Playlist grid resolution) without forcing playback to rewind to `1:1:1`.

#### Scenario: Seeking to Bar 9 via the Playlist ruler
- **WHEN** the user clicks Bar 9 on the Playlist ruler while in Song mode
- **THEN** the system dispatches a playhead seek command to Bar 9 (`8 * 3840` ticks), silences currently sounding voices cleanly, and continues or starts playback from Bar 9

## MODIFIED Requirements

### Requirement: Playlist modal Vim and mouse parity
The system SHALL allow navigating tracks and bars (`h`/`l`/`j`/`k`, `0`/`^`/`$`, `gg`/`G`), seeking and playing from cursor (`g<Space>`), placing/slicing/trimming/muting/deleting clips, and applying Visual yank/paste/delete operators via Vim or mouse through the same command pipeline. Normal `x` SHALL delete any clip overlapping the cursor, and new Pattern clips SHALL default to the active pattern's actual length (`patternLength * kTicksPerSixteenth`).

#### Scenario: Yanking and repeating a 4-bar arrangement section
- **WHEN** the user selects clips across tracks in Playlist Visual mode, yanks them, moves the cursor forward 4 bars, and executes a counted paste (`2p`)
- **THEN** all selected Pattern, Audio, and Automation clips duplicate at exact 960 PPQN offsets matching equivalent mouse duplication

#### Scenario: Deleting a multi-bar clip with x from its interior
- **WHEN** a 4-bar Pattern clip spans Bars 1–4 on Track 1 and the user places the Playlist cursor on Bar 3 of Track 1 in `Normal` mode and presses `x`
- **THEN** the overlapping 4-bar clip is removed and the compiled Playlist plan is updated cleanly

#### Scenario: Stamping a 2-bar Pattern clip when Playlist snap is 1 bar
- **WHEN** the active pattern has length 32 steps (2 bars) and Playlist snap is 1 bar, and the user presses `Enter` (or clicks an empty slot) on Track 1 at Bar 1
- **THEN** the newly created Pattern clip has duration `32 * 240` ticks (2 bars) rather than 1 bar
