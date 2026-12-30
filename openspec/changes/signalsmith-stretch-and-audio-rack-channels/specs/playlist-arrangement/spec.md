# Spec Delta: playlist-arrangement

## MODIFIED Requirements

### Requirement: Playlist Pattern clips and in-RAM Audio clips
The system SHALL allow placing, moving, trimming, slicing, muting, and deleting Pattern clips and in-RAM Audio clips on any Playlist track with independent clip start tick, duration, audio source offset, gain, stereo pan, and mixer insert routing.

#### Scenario: Playing overlapping Pattern and Audio clips on the Playlist
- **WHEN** Track 1 plays a Pattern clip while Track 2 plays a trimmed in-RAM Audio clip routed to Insert 05 with custom gain and stereo pan
- **THEN** both clips render concurrently in sample-accurate sync through their respective mixer inserts with constant-power stereo panning and zero real-time heap allocations

## ADDED Requirements

### Requirement: Automatic Audio Clip channel creation and bidirectional sync
The system SHALL automatically create or reuse a linked `[AUDIO]` Channel Rack row whenever an Audio clip is added to the Playlist via command, drag-and-drop, sample picker, or recorded take import, and SHALL keep `:cliproute` and `:clipgain` synchronized with the linked `[AUDIO]` channel row.

#### Scenario: Adding an Audio clip to the Playlist creates a synced Audio Clip channel
- **WHEN** the user adds an Audio clip to the Playlist via `:clip audio`, OS/Browser drag-and-drop, `gf` from the Playlist, or finishing a live audio recording
- **THEN** the Channel Rack automatically contains a linked `[AUDIO]` channel row matching that clip's audio source, mixer insert, and gain without duplicating rows for repeated placements of the same audio source

#### Scenario: Updating clip routing or gain from the Playlist syncs the Audio Clip channel
- **WHEN** the user executes `:cliproute` or `:clipgain` on a Playlist Audio clip
- **THEN** the linked `[AUDIO]` Channel Rack row updates its target insert or gain to match, and all sibling clips linked to that channel stay synchronized
