# vim-workspace Delta Specification

## ADDED Requirements

### Requirement: PLAY mode key-up tracking and key-repeat deduplication
The system SHALL track currently held QWERTY piano keys while in `PLAY` mode (`P`), suppress duplicate `NoteOn` triggers from OS key auto-repeat while held, emit matching `KeyInput{..., isKeyUp = true}` (`TriggerLiveNote{..., isNoteOn = false}`) events immediately upon physical key release, and flush all held keys cleanly when leaving `PLAY` mode so sustained synth and 808 notes never stick.

#### Scenario: Holding and releasing a QWERTY piano key in PLAY mode
- **WHEN** the user enters `PLAY` mode, holds `'z'` (`C4`) long enough for OS key repeat to fire multiple key-down callbacks, and then releases `'z'`
- **THEN** the engine receives exactly one `NoteOn` for `C4` on initial press and one `NoteOff` for `C4` immediately on release without requiring `Esc`

### Requirement: Arrow-key navigation, gg/G motions, and g<Space> seek-and-play
The system SHALL map physical arrow keys (`Left`/`Right`/`Up`/`Down`) to `h`/`l`/`k`/`j` navigation motions outside text-entry modals (`CommandBar`, `FuzzyPalette`, `SamplePicker`), support `gg` (top/first) and `G` (bottom/last, or `<count>G`) across panes, and support `g<Space>` in `Normal` mode to seek the playhead to the current cursor tick and start playback immediately.

#### Scenario: Navigating with arrow keys and gg/G
- **WHEN** the user is in `Normal` mode in the Channel Rack (or Playlist) and presses `Down`, `Right`, `G`, and `gg`
- **THEN** the cursor moves down, right, to the last channel/track, and back to the first channel/track identically to `j`, `l`, `G`, and `gg`

#### Scenario: Seeking and playing from the cursor with g<Space>
- **WHEN** the user places the Playlist cursor at Bar 5 (or Piano Roll cursor at Beat 3) in `Normal` mode and presses `g` followed by `Space`
- **THEN** the system seeks the playhead to that cursor tick and starts transport playback immediately from that position

### Requirement: Coalesced undo transactions for continuous UI parameter drags
The system SHALL expose an undo-transaction seam (`beginUndoTransaction` / `commitUndoTransaction`) so continuous mouse drags on UI controls (including Transport Bar BPM drags and Mixer fader drags) record one undo snapshot at drag start and commit a single undo history entry on release rather than pushing a snapshot per drag event.

#### Scenario: Undoing a continuous Transport Bar BPM drag in one step
- **WHEN** a user drags the BPM value box in the Transport Bar across 20 mouse-drag events from `120.0` to `140.0` BPM, releases the mouse, and presses `u`
- **THEN** exactly 1 undo entry was recorded for the drag and pressing `u` restores `120.0` BPM directly

## MODIFIED Requirements

### Requirement: Docked split-pane workspace navigation
The system SHALL organize primary DAW views (Transport Bar, Channel Rack, Piano Roll, Playlist, Browser, Mixer/Inspector Pane, and Statusline) into docked panes within a single application window with keyboard pane-focus switching. Vertical focus motions (`Ctrl-w j` and `Ctrl-w k`) SHALL walk the ordered list of currently visible center-stack panes (`[ChannelRack, PianoRoll?, Playlist?]`).

#### Scenario: Switching focus between docked panes with keyboard motions
- **WHEN** the user triggers a directional pane-switch command (such as `Ctrl-w` followed by `h`, `j`, `k`, or `l`)
- **THEN** active keyboard focus moves immediately to the adjacent docked pane and visually highlights the newly focused pane border without opening floating windows

#### Scenario: Walking the visible vertical center stack with Ctrl-w j and Ctrl-w k
- **WHEN** Channel Rack, Piano Roll, and Playlist are all visible and focus starts on Channel Rack
- **THEN** pressing `Ctrl-w j` moves focus to Piano Roll, pressing `Ctrl-w j` again moves focus to Playlist, and pressing `Ctrl-w k` twice walks back up to Piano Roll and then Channel Rack; when Piano Roll is hidden and Playlist is visible, `Ctrl-w j` from Channel Rack focuses Playlist directly

### Requirement: Persistent modal statusline
The system SHALL display a persistent bottom statusline showing the active Vim mode, focused pane, cursor coordinates, pending key count and `showcmd` operator prefix (`g`, `Ctrl-w`, `]`, `[`), live query text (`fuzzyQuery` in `PALETTE` mode and `commandBuffer` in `COMMAND` mode), and live MIDI/audio engine status.

#### Scenario: Statusline feedback during multi-key motion entry
- **WHEN** the user switches modes or types a numeric count prefix in Normal mode
- **THEN** the statusline immediately reflects the current mode badge and pending key sequence

#### Scenario: Statusline feedback during multi-key prefix and Fuzzy Palette entry
- **WHEN** the user presses `g` (or `Ctrl-w`) in `Normal` mode, or opens `/` `PALETTE` mode and types `"clip"`
- **THEN** the statusline displays the pending operator prefix (`g` / `Ctrl-w`) while awaiting the second key, and displays `/ clip` (from `fuzzyQuery`) while typing in `PALETTE` mode

### Requirement: Multi-pane docking with Piano Roll, Browser, and Fuzzy Palette overlay
The system SHALL extend the tiled workspace with toggleable Piano Roll, Playlist, and Browser panes reachable via `Ctrl-w`, plus a modal `/` fuzzy search overlay with mouse hover/click activation, Playlist/Pattern/Export/Recording actions, and `"param:"` execution that prefills `:param <ch> 0 <name> ` in the Command Bar.

#### Scenario: Switching between Channel Rack, Piano Roll, Browser, and Mixer via keyboard
- **WHEN** the user opens the Piano Roll for the focused channel or toggles the Browser pane and navigates with `Ctrl-w` motions
- **THEN** focus highlights the active docked pane cleanly without spawning unmanaged floating tool windows

#### Scenario: Selecting a plugin parameter or action in the Fuzzy Palette by mouse or keyboard
- **WHEN** the user opens `/`, filters to a hosted instrument plugin parameter entry (payload `"param:..."`), and clicks it (or presses `Enter`)
- **THEN** the Fuzzy Palette closes and the workspace enters `COMMAND` mode prefilled with `:param <ch> 0 <paramName> ` ready for the user to type the normalized value and press `Enter`
