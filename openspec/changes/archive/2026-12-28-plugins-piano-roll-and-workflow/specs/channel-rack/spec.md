# Spec Delta

## ADDED Requirements

### Requirement: Dual generator source per channel (Sampler or Instrument Plugin)
The system SHALL allow each Channel Rack channel to operate either as an in-RAM one-shot sampler or as a hosted CLAP/VST3/LV2 instrument plugin while preserving uniform gain, pan, mute, solo, and mixer insert routing.

#### Scenario: Switching a channel to host a synth plugin
- **WHEN** the user loads an instrument plugin onto a Channel Rack channel
- **THEN** step triggers, Piano Roll notes, QWERTY play notes, and live hardware MIDI events for that channel drive the hosted instrument plugin instead of the one-shot sampler

### Requirement: Seamless playback of Piano Roll note clips on channels
The system SHALL allow any channel in the Channel Rack to hold a 960 PPQN Piano Roll note clip in addition to its step-sequencer grid, automatically evaluating Piano Roll notes whenever at least one note is present on that channel.

#### Scenario: Mixing step-sequenced drums and Piano Roll melodies in one pattern
- **WHEN** Channels 1–3 use 16-step drum grids and Channel 4 contains a 960 PPQN Piano Roll melody
- **THEN** all four channels play back in exact sample-accurate sync within the same pattern loop
