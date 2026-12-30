# Spec Delta

## MODIFIED Requirements

### Requirement: Seamless playback of Piano Roll note clips on channels
The system SHALL derive the Channel Rack step-sequencer grid from `PianoRollClip`, displaying the 16-step button grid when every note in the channel is a plain `C4` (`60`) step-aligned `isStepOneShot` hit (or when `gv` step-view override is active) and auto-switching to the Piano Roll mini-preview when pitched, resized, slide, or off-grid notes exist. Legacy `.leeos` v1/v2 `stepMask` bits SHALL migrate into `isStepOneShot` notes on load without duplicating existing `(step * 240, 60)` notes.

#### Scenario: Mixing step-sequenced drums and Piano Roll melodies in one pattern
- **WHEN** Channels 1–3 use 16-step drum grids (`isStepOneShot` hits) and Channel 4 contains a 960 PPQN Piano Roll melody
- **THEN** all four channels play back in exact sample-accurate sync from the unified note schedule within the same pattern loop

#### Scenario: Zero double-triggering and automatic step-grid vs. mini-preview switching
- **WHEN** a channel has step hits in `PianoRollClip` and plays in Pattern or Song mode
- **THEN** `AudioEngine` triggers each hit exactly once from the compiled note schedule (never double-triggering via a separate `stepMask`), the Channel Rack shows the 16-step button grid for plain step hits, and automatically switches to the Piano Roll mini-preview when any note is transposed, resized, off-grid, or marked Slide

#### Scenario: Migrating legacy `.leeos` files with `stepMask`
- **WHEN** the DAW loads a v1 or v2 `.leeos` project containing non-zero `stepMask` bits
- **THEN** each set bit `k` is migrated into a `PianoRollNote{k * 240, 240, 60, 1.0f, false, true}` (skipping if `(k * 240, 60)` already exists) so playback remains bit-identical
