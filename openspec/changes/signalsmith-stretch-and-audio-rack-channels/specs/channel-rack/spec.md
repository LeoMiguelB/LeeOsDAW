# Spec Delta: channel-rack

## ADDED Requirements

### Requirement: Synced Audio Clip channels in the Channel Rack
The system SHALL support an `AudioClip` channel kind in the Channel Rack that mirrors in-RAM Playlist Audio clips, synchronizing mixer insert routing, gain, stereo pan, mute, and solo bidirectionally between the Channel Rack row and its linked Playlist Audio clip(s).

#### Scenario: Adjusting routing, gain, pan, mute, or solo on an Audio Clip channel
- **WHEN** the user changes the target mixer insert (`<`/`>` or `:route`), volume (`-`/`=` or `:vol`), stereo pan (`[[`/`]]` or `:pan`), mute (`M`), or solo (`S`) on an `[AUDIO]` Channel Rack row
- **THEN** all linked Playlist Audio clip(s) immediately reflect the updated routing, gain, pan, mute, and solo state during Song playback

#### Scenario: Displaying Audio Clip badge bar instead of step sequencer buttons
- **WHEN** the Channel Rack renders a row whose channel kind is `AudioClip`
- **THEN** the row replaces the 16-step trigger grid with an `[AUDIO CLIP · M/I#]` badge bar showing its target mixer insert and never mutates step bitmasks

#### Scenario: Attempting step-editing actions on an Audio Clip channel
- **WHEN** the user invokes step-editing actions (`Enter`, `i`, `F`, or clicking the step area) on a focused `[AUDIO]` Channel Rack row
- **THEN** the system leaves step bitmasks unchanged and either focuses the Playlist pane or shows a non-blocking statusline hint

#### Scenario: Deleting an Audio Clip channel removes linked Playlist clips undoably
- **WHEN** the user deletes an `[AUDIO]` Channel Rack row (including when it is the only channel in the rack)
- **THEN** the system removes both the `[AUDIO]` channel row and its linked Playlist Audio clip(s) in one undoable operation so `u` restores both cleanly

### Requirement: Empty Channel Rack on fresh desktop startup
The system SHALL launch fresh interactive desktop sessions with an empty Channel Rack containing zero channels, hardening all keyboard, mouse, focus, and audio-engine paths against zero-channel state and displaying a centered empty-state hint in the Channel Rack pane.

#### Scenario: Launching a fresh desktop session with zero channels
- **WHEN** the user starts the desktop DAW without loading a project file
- **THEN** the Channel Rack opens with zero channels, renders a centered hint (`Empty Channel Rack — :add, gf, or drop audio files here`), accepts navigation and editing commands without out-of-bounds access, and outputs clean silence from the audio engine

#### Scenario: Adding the first channel from an empty Channel Rack
- **WHEN** the Channel Rack is empty and the user runs `:add`, picks a sample via `gf`, or drops an audio file onto the Channel Rack or Playlist
- **THEN** the system creates the new channel cleanly, clamps cursor focus to channel 1, and immediately enables playback and editing
