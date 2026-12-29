# Spec Delta

## ADDED Requirements

### Requirement: Configurable Piano Roll timeline grid snap
The system SHALL support configurable musical grid snap resolutions (`bar`, `1/2`, `1/4`, `1/8`, `1/16`, `1/32`, `1/3`, `1/6`, and `none`) defaulting to `1/16` (`240` ticks at 960 PPQN). The active snap SHALL govern cursor horizontal movement, note placement default duration, note resize increments, quantize target grid, and rendered vertical grid lines. When set to `none`, keyboard movement and resize SHALL use a fine micro-step (`15` ticks).

#### Scenario: Switching snap to triplet or quarter notes
- **WHEN** the user sets Piano Roll snap to `1/3` (`640` ticks) or `1/4` (`960` ticks) via `:snap` or `gs`
- **THEN** moving left/right advances by that tick increment, inserting a note defaults to that duration, quantizing snaps selected notes to that grid, and the Transport Bar displays the active snap value

### Requirement: Bulk prolong and shorten of highlighted Piano Roll notes
The system SHALL allow users in `VISUAL` mode inside the Piano Roll to prolong or shorten every note within the active rectangular selection by `±count * snap` ticks using `[count]>` and `[count]<`. Bulk resize SHALL clamp each note's duration to at least 1 tick, push an undo snapshot, and remain in `VISUAL` mode so repeated presses adjust the same selection iteratively.

#### Scenario: Prolonging a highlighted chord across multiple notes
- **WHEN** the user selects a three-note chord in Piano Roll `VISUAL` mode and presses `2>` at `1/16` snap (`240` ticks)
- **THEN** all three selected notes increase in duration by `480` ticks while remaining selected in `VISUAL` mode, and pressing `u` after returning to Normal mode restores the prior durations
