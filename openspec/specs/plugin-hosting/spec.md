# plugin-hosting Specification

## Purpose

Provides unified real-time hosting of CLAP, VST3, and LV2 instruments and audio effects with crash-safe out-of-process scanning, headless parameter control, automatic PDC latency reporting, and pop-out plugin GUI windows.

## Requirements

### Requirement: Unified CLAP, VST3, and LV2 plugin hosting
The system SHALL host CLAP (native C SDK), VST3, and LV2 plugins behind a unified real-time plugin node interface supporting both instrument generators on channels and audio effect chains on mixer inserts and the Master Bus.

#### Scenario: Hosting a CLAP or VST3 instrument on a channel
- **WHEN** the user loads a valid CLAP, VST3, or LV2 instrument plugin onto a Channel Rack channel and triggers notes via the Piano Roll, step sequencer, QWERTY play mode, or hardware MIDI
- **THEN** the audio engine delivers sample-accurate note events to the plugin and routes its stereo audio output to the channel's assigned mixer insert without allocating memory or locking mutexes on the real-time thread

#### Scenario: Processing audio through an ordered insert effect chain
- **WHEN** the user inserts one or more effect plugins onto a mixer insert strip
- **THEN** the mixer processes the strip's stereo audio sequentially through each non-bypassed effect plugin in slot order before applying strip fader, pan, and downstream routing

### Requirement: Crash-safe out-of-process plugin scanning and caching
The system SHALL discover and validate installed CLAP, VST3, and LV2 plugins in a separate scanner process, caching valid plugin descriptors to disk and quarantining plugins that crash or time out during scanning.

#### Scenario: Scanning a directory containing a crashing plugin
- **WHEN** a plugin scan encounters a malformed or crashing plugin binary
- **THEN** the scanner subprocess terminates without crashing the main DAW process, records the offending plugin in a persistent blacklist, and continues scanning all remaining plugins

#### Scenario: Loading cached plugin descriptors on subsequent startups
- **WHEN** the application starts and a valid plugin scan cache exists on disk
- **THEN** the DAW populates the plugin catalog from cache without re-probing unchanged binaries

### Requirement: Headless parameter inspection and real-time automation
The system SHALL expose every hosted plugin's automatable parameters (identifier, name, normalized value, and display text) headlessly for keyboard tweaking and fuzzy search without requiring the plugin's native GUI to be open.

#### Scenario: Adjusting a plugin parameter headlessly
- **WHEN** the user selects a hosted plugin parameter via the inspector or fuzzy palette and nudges its value
- **THEN** the engine delivers the normalized parameter update lock-free to the plugin on the next audio callback and updates its displayed value

### Requirement: Pop-out native plugin GUI with focus escape
The system SHALL open a hosted plugin's native editor GUI in a pop-out window on demand (`[go]`) and provide a reliable focus-escape shortcut that returns keyboard control to the main DAW workspace.

#### Scenario: Opening and dismissing a plugin GUI back to the workspace
- **WHEN** the user triggers the pop-out GUI action on a hosted plugin and later presses the focus-escape shortcut or closes the plugin window
- **THEN** the plugin editor opens cleanly when supported (or falls back to headless parameter controls when a plugin has no GUI) and keyboard focus returns reliably to the DAW in Normal mode

### Requirement: Live plugin latency reporting into Mixer DAG PDC
The system SHALL query each hosted plugin's reported processing latency in samples on load, bypass toggle, or latency-changed notification and recompute the Mixer DAG's longest-path Plugin Delay Compensation off the real-time thread.

#### Scenario: Inserting a high-latency effect on one parallel mixer branch
- **WHEN** a user loads a plugin reporting N samples of latency onto Insert 01 while Insert 02 has 0 samples of latency
- **THEN** the Mixer DAG compiler recomputes longest-path PDC and delays Insert 02's branch by N samples so both branches sum phase-aligned at the Master Bus
