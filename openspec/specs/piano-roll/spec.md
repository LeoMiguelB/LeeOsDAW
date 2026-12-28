# piano-roll Specification

## Purpose

Provides a 960 PPQN per-channel Piano Roll note editor supporting arbitrary note pitch, start tick, duration, velocity, FL-style polyphonic Slide notes, modal Vim editing with Visual Block operators, and full mouse click/drag parity.

## Requirements

### Requirement: 960 PPQN melodic note sequencing per channel
The system SHALL store and play back per-channel Piano Roll note events with 960 PPQN start tick, duration in ticks, MIDI pitch (`0..127`), and velocity (`0.0..1.0`), triggering sample-accurate Note On and Note Off events across audio buffer boundaries.

#### Scenario: Playing back overlapping chords and varied note lengths
- **WHEN** a channel contains Piano Roll notes of differing pitches, start ticks, durations, and velocities and transport playback runs
- **THEN** the engine dispatches each Note On and Note Off event at its exact sub-buffer sample offset and wraps cleanly at the pattern loop boundary

#### Scenario: Channel with Piano Roll notes overrides legacy step grid
- **WHEN** a channel contains one or more Piano Roll notes
- **THEN** playback for that channel evaluates its Piano Roll note list (while channels without Piano Roll notes continue playing their 16-step Channel Rack grid)

### Requirement: FL-style Slide (portamento) notes
The system SHALL support designating Piano Roll notes as Slide notes that smoothly glide the pitch of currently sounding notes on the same channel toward the Slide note's target pitch over the Slide note's duration.

#### Scenario: Sliding an 808 or sampler note upward by an octave
- **WHEN** a channel plays a sustained note at `C4` and a Slide note at `C5` spans 240 ticks during that note
- **THEN** the sounding voice smoothly glides its playback pitch from `C4` to `C5` over those 240 ticks without retriggering the sample attack

### Requirement: Modal Vim Piano Roll editing and Visual Block operators
The system SHALL allow users to navigate pitch and time grids in the Piano Roll using counted Vim motions, insert/delete/resize notes, adjust note velocity, toggle Slide status, and apply Visual Block selection operators (yank, delete, counted paste, semitone/octave transpose, and grid quantize).

#### Scenario: Selecting, transposing, and repeating a melodic phrase
- **WHEN** the user selects a 1-bar chord progression in Visual mode inside the Piano Roll, transposes it up by 5 semitones, yanks it, and executes a counted paste (`2p`)
- **THEN** the original and pasted phrases reflect the transposed pitches at exact 960 PPQN offsets without corrupting surrounding notes

### Requirement: Piano Roll mouse click and drag parity
The system SHALL allow users to draw, delete, move, resize, and adjust velocity of Piano Roll notes with the mouse through the identical command mutation pipeline used by keyboard editing.

#### Scenario: Drawing and resizing a note with the mouse
- **WHEN** a user clicks to add a note and drags its right edge to extend its duration in the Piano Roll
- **THEN** the action dispatches typed project commands producing identical model and audio-engine state to the equivalent keyboard commands
