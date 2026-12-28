# audio-engine Specification

## Purpose

Defines the real-time audio processing engine, hardware audio and MIDI device synchronization, sample-accurate musical transport timing, and real-time thread safety guarantees that drive glitch-free sound output.

## Requirements

### Requirement: Real-time audio callback safety
The system MUST execute audio buffer processing without performing dynamic memory allocations, deallocations, blocking synchronization locks, or disk I/O on the real-time audio thread.

#### Scenario: Parameter and structural updates during active playback
- **WHEN** the user modifies parameters, loads samples, or changes routing while audio playback is active
- **THEN** the real-time audio callback processes the buffer within the hardware deadline without acquiring mutexes, allocating heap memory, or performing file I/O

### Requirement: Hardware audio device streaming
The system SHALL stream 32-bit floating-point audio buffers to the selected operating system audio output device at the configured sample rate and buffer size.

#### Scenario: Starting engine with active audio device
- **WHEN** the application initializes or the user selects a valid audio output device, sample rate, and buffer size
- **THEN** the system opens the hardware audio stream and delivers continuous stereo output buffers without buffer underruns under nominal load

#### Scenario: Audio device unavailable or disconnected
- **WHEN** the selected audio output device fails to open or disconnects during operation
- **THEN** the system halts real-time callback streaming cleanly without crashing and reports the disconnected device state to the user interface

### Requirement: High-resolution musical transport clock
The system SHALL maintain a musical transport clock at 960 pulses per quarter note (PPQN) governed by project tempo in beats per minute (BPM) and time signature.

#### Scenario: Sample-accurate step boundary crossing within a buffer
- **WHEN** playback is active and a musical step boundary falls partway through an audio callback buffer
- **THEN** the engine triggers scheduled musical events at the exact sample offset corresponding to that PPQN tick rather than deferring to the next buffer boundary

#### Scenario: Live tempo adjustment during playback
- **WHEN** the user changes project BPM while transport playback is running
- **THEN** the engine updates tick-to-sample advancement on the next callback without stopping playback or dropping scheduled step boundaries

### Requirement: Lock-free state and telemetry exchange
The system SHALL exchange structural updates, retired objects, and playback telemetry between the user interface thread and the real-time audio thread exclusively via non-blocking lock-free communication.

#### Scenario: Playhead and CPU load telemetry reporting
- **WHEN** transport playback is running
- **THEN** the real-time audio thread publishes current playhead position (bar, beat, tick) and callback processing load so the user interface can display live telemetry without blocking audio execution

#### Scenario: Safe reclamation of replaced audio state
- **WHEN** the user interface thread submits a replacement engine state snapshot to the real-time audio thread
- **THEN** the real-time audio thread swaps to the new state at the start of a callback and returns the retired state for asynchronous cleanup off the real-time thread

### Requirement: Deterministic headless system-test and offline execution
The system SHALL support stepping the full command, MIDI, sample-loading, and audio-callback pipeline deterministically in a headless environment without requiring physical audio or MIDI hardware devices.

#### Scenario: Reproducible offline rendering across variable buffer sizes
- **WHEN** an identical sequence of project commands, sample buffers, and timestamped MIDI events is stepped through the headless engine across arbitrary or dynamically changing buffer sizes
- **THEN** the engine produces finite stereo floating-point audio free of `NaN` or `Inf` values and matches reference golden renders within floating-point tolerance
