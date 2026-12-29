# Spec Delta

## ADDED Requirements

### Requirement: Steps and Piano Roll notes sound together on a channel
The system SHALL play a channel's step-sequence hits and its Piano Roll notes concurrently in both Pattern and Song transport modes. The presence of Piano Roll content on a channel SHALL NOT suppress its step hits, and deleting Piano Roll notes SHALL NOT change step playback.

#### Scenario: Channel with both steps and notes sounds both
- **WHEN** a channel has active steps and Piano Roll notes in the active pattern and playback runs
- **THEN** step hits trigger at their steps (nominal pitch 60, velocity 1.0) and Piano Roll notes trigger at their ticks/pitches, including at coincident ticks

#### Scenario: Steps become audible in the Piano Roll view context
- **WHEN** a user programs steps on a channel and opens its Piano Roll
- **THEN** the steps are visible as minimum-length notes and continue to sound during playback

### Requirement: Channel pitch transpose command
The system SHALL allow setting a sampler channel's pitch transpose via `:pitch [<ch>] <semitones>` with `<ch>` 1-based (focused channel when omitted) and semitones in `[-48, 48]`. The transpose SHALL apply to sampler voices at trigger time (pitch slides follow the live value), SHALL be undoable, and SHALL persist in saved projects. Plugin-instrument channels SHALL be unaffected (their pitch comes from note events).

#### Scenario: Setting pitch from the command bar
- **WHEN** the user runs `:pitch 4 -12` or `:pitch -12` on the focused channel
- **THEN** subsequent sampler triggers on that channel play one octave lower, the change appears in undo history, and save/load preserves it

#### Scenario: Out-of-range pitch rejected
- **WHEN** the user runs `:pitch 4 99`
- **THEN** the command is rejected with an error and the channel pitch is unchanged

### Requirement: FL-exact fill preset surface with replace default
The system SHALL offer step-fill presets matching FL Studio: the Channel Rack right-click menu SHALL contain exactly Fill each 2 steps, Fill each 4 steps, and Fill each 8 steps (whole-pattern replace, hits from step 1), and the fuzzy palette SHALL offer every-2/every-4/every-8 fills plus Clear. Generic intervals and `add`/`toggle` modes SHALL remain available only via `F` counts and `:fill`.

#### Scenario: Right-click menu matches FL presets
- **WHEN** the user right-clicks a Channel Rack row
- **THEN** the menu lists Fill each 2 steps, Fill each 4 steps, and Fill each 8 steps — no 1/3/6-step, add, or clear entries
