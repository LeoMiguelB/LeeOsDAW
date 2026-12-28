# Spec Delta

## ADDED Requirements

### Requirement: Out-of-process live plugin sandboxing and isolation modes
The system SHALL host live CLAP, VST3, and LV2 plugins in isolated worker subprocesses (`leeos_plugin_host`) behind the unified plugin interface, supporting three runtime isolation modes (`per-plugin`, `shared`, and `off`) defaulting to `per-plugin`.

#### Scenario: Isolating a crashing plugin in per-plugin mode
- **WHEN** two plugins are loaded in `per-plugin` mode and one plugin crashes during audio processing or GUI interaction
- **THEN** only the crashed plugin's worker terminates while the other plugin and the main DAW continue playing without interruption

#### Scenario: Grouping plugins in shared sandbox mode
- **WHEN** the user selects `shared` mode and loads multiple plugins
- **THEN** all newly sandboxed plugins execute inside a single isolated worker process so a plugin crash terminates that worker without crashing the main DAW

#### Scenario: Falling back to in-process mode
- **WHEN** the user explicitly selects `off` mode
- **THEN** newly loaded plugins execute in-process with zero IPC overhead

### Requirement: Bounded-deadline real-time IPC over shared memory
The system SHALL exchange stereo audio, sidechain audio, sample-accurate events, and normalized parameters with plugin worker processes through fixed-size shared memory synchronized with a bounded monotonic wait deadline, keeping the DAW audio thread allocation-free and lock-free.

#### Scenario: Processing audio and sidechain within the real-time deadline
- **WHEN** the audio engine invokes a sandboxed plugin for a block of samples within the configured deadline
- **THEN** the worker returns processed stereo output with zero heap allocations on the DAW audio thread and propagates reported latency samples into Mixer DAG PDC

#### Scenario: Guarding against a hung or stalled plugin worker
- **WHEN** a plugin worker exceeds the bounded real-time wait deadline during an audio block
- **THEN** the DAW audio thread immediately outputs silence for that slot without blocking, emits a real-time diagnostic timeout event, and keeps the rest of the mix running

### Requirement: Live plugin crash survival, state caching, and reload recovery
The system SHALL cache the last valid state bytes of each sandboxed plugin off the real-time thread, detect worker crashes cleanly, keep the DAW session alive outputting silence on the affected slot, log crash diagnostics, and restore the plugin into a fresh worker on reload.

#### Scenario: Surviving an audio-thread crash inside a worker
- **WHEN** a sandboxed plugin worker crashes during audio processing (verified via `--self-test-crash-audio`)
- **THEN** the DAW detects termination, outputs silence for the crashed slot, marks the slot as crashed, records the failure in `leeosdaw.log`, and keeps all other channels and mixer strips playing

#### Scenario: Surviving a GUI crash inside a worker
- **WHEN** a sandboxed plugin worker crashes while opening or displaying its native GUI (verified via `--self-test-crash-gui`)
- **THEN** the DAW survives without exiting, marks the slot as crashed, and preserves cached state bytes for recovery

#### Scenario: Reloading a crashed plugin from cached state
- **WHEN** the user triggers reload on a crashed plugin slot
- **THEN** the DAW spawns a replacement worker, loads the plugin, restores the last cached state bytes, clears the crashed status, and resumes audio output

## MODIFIED Requirements

### Requirement: Pop-out native plugin GUI with focus escape
The system SHALL open a hosted plugin's native editor GUI in a pop-out window on demand (`[go]`) and provide a reliable focus-escape shortcut that returns keyboard control to the main DAW workspace. Sandboxed plugins SHALL open their native editor in a worker-owned floating top-level window rather than cross-process window embedding, sending an IPC notification on close or focus escape.

#### Scenario: Opening and dismissing a plugin GUI back to the workspace
- **WHEN** the user triggers the pop-out GUI action on a hosted plugin and later presses the focus-escape shortcut (`Ctrl-Esc`) or closes the plugin window
- **THEN** the plugin editor opens cleanly in a worker-owned floating window when supported (or falls back to headless parameter controls when a plugin has no GUI) and keyboard focus returns reliably to the DAW in Normal mode
