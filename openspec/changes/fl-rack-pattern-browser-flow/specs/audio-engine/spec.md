# audio-engine Delta Specification

## ADDED Requirements

### Requirement: Real-time safe channel count contraction and shared sample retirement
The system SHALL support contracting the active channel count on the real-time audio thread without heap allocations or locks when channels are deleted, and SHALL retire replaced sample pointers without freeing sample data still referenced by other channels or audio clips.

#### Scenario: Contracting active channels during playback after channel deletion
- **WHEN** a channel is deleted while audio playback is active and the engine receives a channel-count contraction command
- **THEN** the real-time audio thread deactivates trailing channel slots, stops any voices belonging to removed slots cleanly, and pushes retired pointers to the lock-free trash queue without allocating or blocking

#### Scenario: Reaping trash queue while cloned or moved channels share a sample
- **WHEN** two channels reference the same loaded sample data and one channel is deleted, replaced, or moved
- **THEN** the trash queue reaper retains the shared sample allocation as long as any active channel or Playlist audio clip still references it, preventing use-after-free on the real-time audio thread
