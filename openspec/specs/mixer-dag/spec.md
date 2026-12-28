# mixer-dag Specification

## Purpose

Models audio mixing and signal routing as a Directed Acyclic Graph (DAG) of insert strips and a Master Bus with floating-point headroom, longest-path latency compensation, constant-power panning, metering, and glitch-free routing updates.

## Requirements

### Requirement: Directed Acyclic Graph signal routing and summing
The system SHALL model mixer insert strips, buses, and the Master Bus as nodes in a Directed Acyclic Graph (DAG) and process upstream audio nodes in topological order before summing into downstream destinations.

#### Scenario: Multi-channel summing into an insert and Master Bus
- **WHEN** multiple channels route to mixer insert strips that in turn route to the Master Bus
- **THEN** each insert strip processes the sum of its assigned inputs before the Master Bus sums all routed insert outputs for hardware delivery

#### Scenario: Rejecting feedback routing cycles
- **WHEN** a user attempts to create a routing connection from a mixer node directly or indirectly back into one of its own upstream ancestors
- **THEN** the system rejects the cyclic connection, keeps the existing valid routing active, and informs the user of the invalid cycle

### Requirement: Insert strip level, pan law, mute, and solo controls
The system SHALL provide each mixer insert strip and the Master Bus with a volume fader, stereo pan control applying a constant-power pan law, mute toggle, and solo toggle operating at 32-bit floating-point precision.

#### Scenario: Constant-power stereo panning
- **WHEN** a centered mono signal on an insert strip is panned smoothly toward hard left or hard right
- **THEN** the system applies constant-power attenuation (such as -3 dB at center) so perceived loudness stays uniform across the stereo field without zipper noise

#### Scenario: Internal headroom before Master Bus attenuation
- **WHEN** summed insert signals temporarily exceed 0 dBFS internally while the Master Bus fader is attenuated below 0 dBFS
- **THEN** the internal signal retains full waveform fidelity without digital clipping at the intermediate insert stage

#### Scenario: Soloing one or more mixer insert strips
- **WHEN** the user enables solo on one or more insert strips
- **THEN** only the soloed strips (and their downstream bus paths to Master) remain audible until solo is cleared

### Requirement: Real-time peak level metering
The system SHALL compute and expose stereo peak signal levels for every active mixer insert strip and the Master Bus for visual display.

#### Scenario: Viewing mixer levels during playback
- **WHEN** audio flows through mixer insert strips and the Master Bus
- **THEN** each strip's left and right peak levels update continuously for UI rendering without blocking the audio callback

### Requirement: Longest-path latency calculation and delay compensation
The system SHALL traverse the mixer DAG whenever routing or node latency changes to compute the longest latency path into every summing node and delay faster incoming branches so parallel signals arrive in sample-accurate alignment.

#### Scenario: Aligning parallel paths with unequal node latency
- **WHEN** an audio source splits or routes across parallel mixer branches where one branch reports N samples of processing latency and another reports 0 samples before converging at a downstream bus
- **THEN** the system delays the 0-sample branch by N samples so both branches sum at the exact same sample tick without phase cancellation or flamming

#### Scenario: Zero-latency pass-through when all nodes report zero latency
- **WHEN** every node in the active mixer graph reports 0 samples of processing latency
- **THEN** the system computes a 0-sample longest path and introduces zero additional compensation latency at the Master Bus

### Requirement: Ordered effect plugin slots on mixer inserts and Master Bus
The system SHALL support attaching an ordered chain of audio effect plugins (with per-slot bypass and remove controls) to any mixer insert strip (`1..16`) and the Master Bus inside the compiled DAG plan.

#### Scenario: Bypassing and reordering insert effects during live playback
- **WHEN** the user adds, bypasses, or removes an effect plugin on a mixer insert while audio playback is running
- **THEN** the UI thread compiles and atomically swaps a replacement audio plan with updated PDC delays, retiring the previous plan off the real-time thread without audio dropouts or heap allocations on the callback

### Requirement: Weighted parallel pre-fader and post-fader mixer sends
The system SHALL allow any mixer insert strip (`1..16`) to route weighted parallel sends (with independent linear/dB send level and pre-fader or post-fader tap point) to multiple downstream insert buses and the Master Bus while continuing to reject cyclic graphs.

#### Scenario: Routing a parallel reverb send alongside the dry bus
- **WHEN** Insert 01 routes to Master at `0 dB` AND sends post-fader to Insert 05 (a wet reverb bus routed to Master) at `-6 dB`
- **THEN** both dry and wet paths sum cleanly at Master, adjusting Insert 01's fader scales the post-fader send proportionally (while a pre-fader send remains independent of Insert 01's fader), and longest-path PDC aligns both branches sample-accurately

### Requirement: Auxiliary sidechain bus routing into effect plugins
The system SHALL allow routing a mixer insert strip's audio as a zero-gain auxiliary sidechain key input into a downstream insert strip's effect plugins without summing the key signal directly into the target insert's main audio bus.

#### Scenario: Sidechaining a bass insert from a kick insert
- **WHEN** Insert 01 (Kick) is routed as a sidechain input to Insert 04 (Bass) via `:sidechain ins1 ins4`
- **THEN** Insert 04's FX plugins receive Insert 01's delay-aligned stereo audio on their auxiliary sidechain input slice while Insert 01's audio does not bleed into Insert 04's main output sum
