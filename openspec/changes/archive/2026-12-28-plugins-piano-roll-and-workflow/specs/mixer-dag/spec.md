# Spec Delta

## ADDED Requirements

### Requirement: Ordered effect plugin slots on mixer inserts and Master Bus
The system SHALL support attaching an ordered chain of audio effect plugins (with per-slot bypass and remove controls) to any mixer insert strip (`1..16`) and the Master Bus inside the compiled DAG plan.

#### Scenario: Bypassing and reordering insert effects during live playback
- **WHEN** the user adds, bypasses, or removes an effect plugin on a mixer insert while audio playback is running
- **THEN** the UI thread compiles and atomically swaps a replacement audio plan with updated PDC delays, retiring the previous plan off the real-time thread without audio dropouts or heap allocations on the callback
