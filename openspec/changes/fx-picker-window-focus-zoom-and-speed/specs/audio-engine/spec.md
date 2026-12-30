## ADDED Requirements

### Requirement: Window-aware Pattern and Song transport mode selection on start-from-stopped
The system SHALL automatically align the transport mode (`Pattern` vs. `Song`) with the currently focused workspace pane whenever playback transitions from stopped to playing via `TogglePlay` (`Space`) or `TogglePause` (`Ctrl+Space`), while preserving explicit manual switching via `Ctrl-t` or `:mode`.

#### Scenario: Starting playback from stopped while focused on Playlist enters Song mode
- **GIVEN** the transport is stopped in `Pattern` mode and keyboard focus is on the Playlist pane
- **WHEN** the user triggers `TogglePlay` (`Space`) or `TogglePause` (`Ctrl+Space`)
- **THEN** the transport mode automatically switches to `Song` before starting playback
- **AND** playback begins in `Song` mode without resetting a previously sought playhead tick

#### Scenario: Starting playback from stopped while focused on Channel Rack or Piano Roll enters Pattern mode
- **GIVEN** the transport is stopped in `Song` mode and keyboard focus is on the Channel Rack or Piano Roll pane
- **WHEN** the user triggers `TogglePlay` (`Space`) or `TogglePause` (`Ctrl+Space`)
- **THEN** the transport mode automatically switches to `Pattern` before starting playback

#### Scenario: Starting playback from stopped while focused on Mixer or Browser preserves transport mode
- **GIVEN** the transport is stopped in either `Pattern` or `Song` mode and keyboard focus is on the Mixer or Browser pane
- **WHEN** the user triggers `TogglePlay` (`Space`) or `TogglePause` (`Ctrl+Space`)
- **THEN** the current transport mode is preserved unchanged

#### Scenario: Playhead-preserving transport mode switch retains post-slice playhead tick
- **GIVEN** the transport is stopped in `Pattern` mode, the user focuses the Playlist pane, and slices a clip at tick `T > 0` (seeking the playhead to `T`)
- **WHEN** the user presses `Space` (`TogglePlay`) or `Ctrl+Space` (`TogglePause`)
- **THEN** the audio engine switches to `Song` mode without resetting the transport clock to tick `0`
- **AND** audio rendering begins at exact tick `T` with zero heap allocations on the real-time audio thread
