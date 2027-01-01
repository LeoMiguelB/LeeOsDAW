# Spec Delta

## ADDED Requirements

### Requirement: Playlist resize to natural duration restores unity stretch
The system SHALL restore a Playlist audio clip's exact 1x stretch ratio when its requested duration matches the natural duration of its remaining source segment at the current BPM, without changing its configured pitch offset.

#### Scenario: Repeatedly stretching and returning to natural duration
- **WHEN** a Playlist audio clip is stretched away from and resized back to its natural source-segment duration, repeatedly
- **THEN** its duration matches that natural duration, its stretch ratio is exactly 1x, and rendered audio retains the source pitch

#### Scenario: Preserving an intentional pitch offset through resize
- **WHEN** a Playlist audio clip with an explicit pitch offset is stretched to a non-1x duration and returned to natural duration
- **THEN** the offset remains unchanged and rendered audio retains the pitch implied by that offset at both stretch ratios
