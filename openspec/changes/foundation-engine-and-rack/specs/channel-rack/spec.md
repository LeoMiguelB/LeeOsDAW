# Spec Delta

## Purpose

Provides a decoupled instrument and sampler channel rack with pattern-based step sequencing, non-destructive in-RAM one-shot sample playback, voice choking, and live note triggering.

## ADDED Requirements

### Requirement: Pattern step sequencing across channels
The system SHALL allow users to create and edit channels within an active pattern where each channel holds a grid of discrete rhythmic step triggers looped over the pattern length.

#### Scenario: Toggling and playing back active steps
- **WHEN** the user activates steps on one or more channels and starts transport playback
- **THEN** each active step triggers its channel's sound generator at the step's exact musical beat division and wraps seamlessly at the end of the pattern loop

#### Scenario: Modifying steps during live playback
- **WHEN** the user toggles a step on or off while transport playback is running
- **THEN** the updated step state takes effect immediately on the next pass of the playhead without interrupting audio output

### Requirement: Non-destructive in-RAM one-shot sample playback
The system SHALL load audio sample files asynchronously into memory and play them back on sampler channels without modifying the source audio files on disk.

#### Scenario: Loading a sample while audio is playing
- **WHEN** the user assigns an audio file from disk to a sampler channel during active playback
- **THEN** decoding and memory allocation occur off the real-time audio thread and the sample becomes playable once ready without causing audio dropouts

#### Scenario: Unsupported or missing sample file
- **WHEN** the user attempts to load a missing, unreadable, or unsupported audio file into a channel
- **THEN** the system preserves the channel's previous state and surfaces a clear load error message

### Requirement: Per-channel voice controls and Cut Self choking
The system SHALL provide per-channel gain, stereo pan, mute, solo, pitch offset, and an optional Cut Self mode that terminates any currently sounding voice on that channel when a new trigger arrives.

#### Scenario: Retriggering an 808 or hi-hat channel with Cut Self enabled
- **WHEN** a sampler channel has Cut Self enabled and a new step or live note triggers while a previous voice on that channel is still decaying
- **THEN** the previous voice ramps down cleanly without an audible click as the new voice starts, preventing overlapping low-end buildup

#### Scenario: Standard polyphonic overlap with Cut Self disabled
- **WHEN** a sampler channel has Cut Self disabled and a new trigger arrives before the previous sample finishes playing
- **THEN** both voices continue sounding concurrently up to the channel's polyphony limit

### Requirement: Decoupled channel-to-mixer insert assignment
The system SHALL allow each channel in the rack to route its audio output independently to any selected mixer insert strip or directly to the Master Bus.

#### Scenario: Reassigning a channel's target mixer insert
- **WHEN** the user changes a channel's target insert number (for example, from Master to Insert 01)
- **THEN** subsequent audio produced by that channel flows through the newly selected mixer insert strip

### Requirement: Live hardware MIDI and modal QWERTY triggering
The system SHALL allow the currently focused or armed channel to be triggered live at pitched semitone offsets via connected external MIDI input devices across all UI modes, and via computer keyboard keys when play mode is active.

#### Scenario: Playing an external MIDI controller while editing in Normal mode
- **WHEN** a connected hardware MIDI controller sends Note On messages while the workspace is in Normal navigation mode
- **THEN** the armed channel plays the corresponding pitched sound immediately without switching modes or executing keyboard navigation commands
