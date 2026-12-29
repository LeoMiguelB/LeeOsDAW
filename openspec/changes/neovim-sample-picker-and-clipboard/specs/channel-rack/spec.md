# Spec Delta

## ADDED Requirements

### Requirement: Sample preview waveform and metadata decoding
The system SHALL decode sample preview metadata off the real-time audio thread—including sample rate, bit depth, channel count, frame count, duration, peak dBFS, and 64 downsampled normalized waveform amplitude bins—while discarding stale preview results when the user moves the selection before decoding finishes.

#### Scenario: Inspecting metadata and waveform bins for a selected sample
- **WHEN** a user highlights an audio file inside the Sample Picker
- **THEN** preview decoding runs off the real-time thread and reports accurate sample rate, bit depth, channel count, length in frames/seconds, peak dBFS, and 64 waveform peaks without blocking audio playback

#### Scenario: Discarding stale preview decodes during rapid scrolling
- **WHEN** the user scrolls quickly across multiple samples so earlier preview requests complete after newer ones
- **THEN** only the preview matching the latest request ID is displayed and auditioned, and stale decoded buffers are discarded cleanly

### Requirement: Load sample into a newly created channel
The system SHALL allow loading a sample directly into a newly created sampler channel named after the audio file stem without modifying existing channels.

#### Scenario: Creating a channel from a selected sample
- **WHEN** the user triggers the load-as-new-channel action for `/path/to/Snare_Tight_03.wav`
- **THEN** a new sampler channel named `Snare_Tight_03` is appended (if capacity remains), the sample loads asynchronously into that channel, and existing channels remain unchanged
