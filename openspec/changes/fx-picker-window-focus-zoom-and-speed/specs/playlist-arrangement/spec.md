## ADDED Requirements

### Requirement: Unclipped zoom-accurate waveform and automation curve rendering
The system SHALL render Playlist Audio clip waveform peaks and Automation clip breakpoint curves in unclipped full-clip timeline coordinates clipped to the visible clip rectangle, so zooming into or scrolling past a clip boundary never compresses the waveform or automation envelope into the visible viewport.

#### Scenario: Zoomed-in Audio clip renders only the visible slice of its waveform peaks
- **GIVEN** an Audio clip spanning ticks `[0, 15360)` (4 bars) with a transient peak at bar 2 (`tick = 3840`)
- **WHEN** the Playlist viewport is zoomed in and scrolled to `[3840, 7680)` (bar 2 only)
- **THEN** the waveform peak geometry is computed across the unclipped full clip pixel width `(fullX, fullW)` and clipped to the visible clip bounds
- **AND** the visual transient peak aligns with the exact pixel coordinate of tick `3840` rather than being compressed into the visible box

#### Scenario: Zoomed-in Automation clip renders breakpoint curves at true timeline coordinates
- **GIVEN** an Automation clip spanning multiple bars with control points at bar boundaries
- **WHEN** the Playlist viewport is zoomed in so the clip extends beyond the left or right edge of the viewport
- **THEN** the automation polyline and control-point handles are positioned using the unclipped `(fullX, fullW)` geometry clipped to the visible clip bounds
- **AND** visible segments match the exact interpolated automation value at every visible tick

### Requirement: Exact visual and audio slice alignment with post-cut playhead playback
The system SHALL slice Audio clips at the exact cursor tick with accurate `sourceOffsetSamples` and recomputed 64-bin windowed waveform peaks for both halves across all zoom levels, and SHALL position the playhead at `sliceTick` so starting playback immediately plays from the cut point.

#### Scenario: Slicing an Audio clip while zoomed in preserves sample offset and starts playback from the cut point
- **GIVEN** an Audio clip on Playlist Track 1 spanning `[0, 15360)` while stopped in `Pattern` mode with the Playlist zoomed in
- **WHEN** the user places the cursor at `sliceTick = 5760`, presses `S` to slice, and then presses `Space` (or `Ctrl+Space`)
- **THEN** the right half starts at `sliceTick = 5760` with `sourceOffsetSamples` matching the exact sample offset at `5760` ticks and both halves have recomputed 64-bin windowed waveform peaks
- **AND** playback starts in `Song` mode at exact tick `5760` rather than tick `0`
