# Spec Delta

## ADDED Requirements

### Requirement: Playlist playhead follows song position
The system SHALL display the Playlist playhead at the absolute song position (`absoluteTick mod songLength`), independent of the active pattern's length, in Song transport mode.

#### Scenario: Playhead tracks song across pattern boundaries
- **WHEN** Song playback runs past the first pattern loop with an active pattern shorter than the song
- **THEN** the Playlist playhead continues advancing through the song timeline instead of wrapping at each pattern loop

### Requirement: Pan automation lanes via :auto pan
The system SHALL support `:auto pan <track> <bar> <bars> <target> <v0> <v1>` to create a two-point pan automation clip, while bare `:auto …` SHALL continue to create gain automation with unchanged syntax. Pan values SHALL be normalized `0..1` mapping to `-1..+1` during Song playback.

#### Scenario: Creating a pan lane
- **WHEN** the user runs `:auto pan 2 1 4 ins1 1.0 0.0`
- **THEN** a pan automation clip appears on track 2 targeting insert 1, sweeping left-to-right over 4 bars in Song playback

### Requirement: Pattern clone, delete, and rename
The system SHALL provide `:patclone [<idx> [name]]` (clone into first free slot, then select it), `:patdel <idx>` (tombstone the slot; indices stay stable), and `:patrename [<idx>] <name>`. Selecting a tombstoned slot SHALL revive it as a fresh empty pattern. All three SHALL be undoable.

#### Scenario: Cloning a pattern selects the copy
- **WHEN** the user runs `:patclone 2 "Hook"`
- **THEN** pattern 2's steps, notes, and length are copied into the first free slot named `Hook`, the copy becomes active, and `u` returns to the previous pattern

#### Scenario: Deleting a pattern keeps playlist indices stable
- **WHEN** patterns 1..3 exist, pattern clips reference 2 and 3, and the user runs `:patdel 2`
- **THEN** slot 2 is tombstoned (empty), clips that referenced pattern 2 are removed, clips referencing pattern 3 still play pattern 3, and selecting slot 2 revives it as a fresh empty pattern

#### Scenario: Last pattern cannot be deleted
- **WHEN** only one live (non-tombstone) pattern remains and the user runs `:patdel` on it
- **THEN** the command is rejected and the pattern bank is unchanged

#### Scenario: Deleting the active pattern falls back
- **WHEN** the user deletes the active pattern while other live patterns remain
- **THEN** the first remaining live pattern becomes active
