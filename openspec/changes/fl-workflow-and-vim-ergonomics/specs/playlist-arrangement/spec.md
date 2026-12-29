# Spec Delta

## ADDED Requirements

### Requirement: Configurable Playlist timeline grid snap
The system SHALL apply the active timeline grid snap resolution (`bar`, `1/2`, `1/4`, `1/8`, `1/16`, `1/32`, `1/3`, `1/6`, and `none`) when navigating, placing, and resizing clips on the Playlist timeline. Playlist snap SHALL default to `bar` (`3840` ticks) independently of Piano Roll snap, or accept explicit `:snap pl <val>` / `:snap <val>` updates.

#### Scenario: Snapping Playlist placement to half-bar increments
- **WHEN** the user configures Playlist snap to `1/2` (`1920` ticks) and moves right or inserts a clip
- **THEN** the Playlist cursor advances by `1920` ticks and newly placed clips use `1920` ticks as their default duration

### Requirement: Bulk resize of highlighted Playlist clips
The system SHALL allow users in `VISUAL` mode inside the Playlist to prolong or shorten every clip intersecting the active track/time selection by `±count * playlistSnap` ticks using `[count]>` and `[count]<`, clamping durations to a safe minimum (`240` ticks) while remaining in `VISUAL` mode.

#### Scenario: Extending multiple arranged clips together
- **WHEN** the user selects two clips across Tracks 1 and 2 in Playlist `VISUAL` mode and presses `>` with `bar` snap (`3840` ticks)
- **THEN** both clips extend by `3840` ticks while staying selected in `VISUAL` mode, and pressing `u` in Normal mode restores their previous durations
