# Spec Delta

## ADDED Requirements

### Requirement: Real-time safe sample audition voice
The system MUST provide a dedicated lock-free single-voice sample audition playback path routed to the Master Bus that operates independently of Channel Rack slots and transport state, performs zero heap allocations or locks on the audio thread, applies a short anti-click fade-out when stopped or replaced, and returns retired sample buffers for off-thread reclamation.

#### Scenario: Auditioning a sample while transport is stopped or playing
- **WHEN** an audition command arrives with a decoded sample buffer
- **THEN** the engine plays the sample once through the Master Bus at unity gain regardless of whether transport playback is running, without modifying any channel's assigned sample, step grid, or mute/solo state

#### Scenario: Replacing or stopping an active audition without clicks
- **WHEN** a new audition sample arrives or a stop-audition command arrives while an audition voice is sounding
- **THEN** the previous audition voice ramps down smoothly over approximately 2 ms to avoid an audible discontinuity, its retired buffer is returned for off-real-time reclamation, and no dynamic allocation or blocking occurs on the audio thread

#### Scenario: Reporting live audition playhead progress
- **WHEN** an audition voice is playing back a sample buffer
- **THEN** the engine publishes normalized audition progress in `[0.0, 1.0]` atomically so the preview waveform playhead tracks playback, resetting to an inactive sentinel once playback finishes or stops
