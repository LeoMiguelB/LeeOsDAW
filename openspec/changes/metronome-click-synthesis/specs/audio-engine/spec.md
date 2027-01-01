# Spec Delta

## ADDED Requirements

### Requirement: Metronome renders a synthesized percussive click
The system SHALL render each metronome beat as a deterministic, synthesized percussive click with a band-limited transient, a resonant pitched body, a fast attack, and a smooth decay within roughly 30 ms.

#### Scenario: Accented and regular clicks remain distinct
- **WHEN** the system renders an accented beat and a regular beat at the same sample rate and gain
- **THEN** the accented click has a higher pitched body and greater peak level than the regular click

#### Scenario: Click onset and decay avoid boundary artifacts
- **WHEN** the system renders either click into a silent buffer
- **THEN** the first sample is below the click's peak, transient energy is present above the pitched body's frequency, and the waveform approaches silence smoothly by the end of the click

#### Scenario: Click synthesis stays real-time safe and deterministic
- **WHEN** identical click parameters are rendered repeatedly on the audio thread
- **THEN** the output is identical and synthesis performs no heap allocation, blocking lock, or shared mutable state access

#### Scenario: Click writes preserve existing mix and beat placement
- **WHEN** the engine renders metronome events into an existing stereo output buffer
- **THEN** each click is added to both channels at the event's sample offset without replacing existing samples, and metronome enablement and beat gating remain unchanged
