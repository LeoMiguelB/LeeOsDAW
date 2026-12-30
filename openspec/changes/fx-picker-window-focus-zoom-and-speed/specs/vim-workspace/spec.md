## ADDED Requirements

### Requirement: Window-aware Insert mode on Playlist
The system SHALL scope `InsertStep` (`i`) input handling to the currently focused pane so that entering Insert mode on the Playlist edits Playlist clips rather than mutating Channel Rack steps, and Channel Rack step insertion executes strictly when `FocusedPane::ChannelRack` is focused.

#### Scenario: Placing and deleting clips in Playlist Insert mode
- **GIVEN** keyboard focus is on the Playlist pane and the user enters Insert mode via `i`
- **WHEN** the user presses `h`/`l` (move cursor by Playlist snap), `j`/`k` (move tracks), `Space` or `Enter` (toggle/place active Pattern clip at cursor), or `x` (delete clip at cursor)
- **THEN** `Space` or `Enter` toggles/places the active Pattern clip at `(playlistTrack, playlistTick)` and advances `playlistTick` right by `playlistSnapTicks`
- **AND** `x` deletes any clip at `(playlistTrack, playlistTick)`
- **AND** zero Channel Rack steps are modified

#### Scenario: Channel Rack Insert mode does not fire for non-ChannelRack panes
- **GIVEN** keyboard focus is on Mixer or Browser and the user enters Insert mode
- **WHEN** the user presses `Space`, `Enter`, or `x`
- **THEN** no Channel Rack `ToggleStep` or `SetStep` command is emitted

### Requirement: Smooth movement speed multiplier and momentary Alt acceleration
The system SHALL provide a persistent movement speed multiplier (`1x` -> `4x` -> `8x`) cycled with `f` in Normal, Visual, and `PlaylistGrab` modes, plus momentary `4x` acceleration while holding `Alt` with `h`/`j`/`k`/`l`, scaling directional motion smoothly without jumping across arbitrary landmarks and displaying active speed multipliers (`> 1x`) in the Statusline.

#### Scenario: Cycling speed multiplier with `f` scales directional motions and updates Statusline
- **GIVEN** the user is in Normal, Visual, or `PlaylistGrab` mode at default `1x` speed
- **WHEN** the user presses `f` once (`4x`) and again (`8x`) and a third time (`1x`)
- **THEN** the Statusline displays `SPD 4x` at `4x`, `SPD 8x` at `8x`, and omits the speed badge at `1x`
- **AND** Playlist and Piano Roll `h`/`l` steps scale by the active multiplier (e.g., at `snap == None`, `15` -> `60` -> `120` ticks per keypress)
- **AND** Mixer `j`/`k` fader nudges scale by the active multiplier (`0.5 dB` -> `2.0 dB` -> `4.0 dB` per keypress)
- **AND** `PlaylistGrab` (`t`/`r`/`M`) directional moves scale by the active multiplier

#### Scenario: Momentary `Alt+h/j/k/l` accelerates by 4x without toggling persistent speed
- **GIVEN** the persistent speed multiplier is `1x`
- **WHEN** the user presses `Alt+l` (or `Alt+h`, `Alt+j`, `Alt+k`) in Playlist, Piano Roll, Mixer, or `PlaylistGrab`
- **THEN** that single motion executes with an effective `4x` multiplier
- **AND** the persistent speed multiplier remains `1x` on subsequent un-modified `h`/`j`/`k`/`l` keypresses
