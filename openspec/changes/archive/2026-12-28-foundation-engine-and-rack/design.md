# Design

## Context

LeeOsDAW is a greenfield DAW repository currently containing domain architecture notes (`notes/2026-12-26-daws-notes.md`, `notes/diagrams.md`, `notes/Daw Improvements.pdf`) and completed Penpot UI wireframes (`01 - Split-Pane Tiled Workspace`, `02 - Piano Roll + Fuzzy Command Palette`, `03 - FL-Style Mixer DAG, Sends & PDC`). See `proposal.md` (`Why` and `What Changes`) for product motivation and Phase 1 scope.

The Phase 1 architecture must satisfy three foundational constraints from day one so we never hit the legacy rewrite traps documented in `notes/Daw Improvements.pdf`:
1. **Hard real-time determinism**: Inside a 128-sample callback at 48 kHz (~2.67 ms budget), the audio thread must never allocate, free, lock a mutex, or touch disk.
2. **Linux-first, Windows-portable**: Development starts on Linux (PipeWire/ALSA/JACK, X11) while keeping 100% of engine/model/UI code portable to Windows (ASIO/WASAPI, Win32) without OS-specific leaks in core modules.
3. **Extensibility to Phases 2 & 3**: Even though Phase 1 only hosts native in-RAM one-shot samplers and Insert/Bus->Master routing, the generator node interface, sample-offset event block, and DAG compiler (including longest-path Plugin Delay Compensation) must cleanly accommodate Phase 2's CLAP/VST3 `PluginNode` + Piano Roll and Phase 3's Playlist + Signalsmith real-time `Stretch` without rewriting the engine core.

## Goals / Non-Goals

**Goals:**
- Establish a clean module boundary between `core/rt` (zero-JUCE-GUI pure C++20 real-time DSP, lock-free queues, clock, sampler voices, DAG execution), `model` (project/pattern/channel/mixer state & commands), and `ui` (JUCE-rendered docked panes + Vim modal state machine).
- Enforce real-time safety automatically in unit/integration tests using Clang's Realtime Sanitizer (`-fsanitize=realtime` / RADSan) where available.
- Route both modal Vim commands/operators and mouse interactions through the same state mutation pipeline so keyboard and mouse never diverge.

**Non-Goals:**
- Using `juce::AudioProcessorGraph` as the core mixer (avoided due to general-purpose overhead and inflexible FL-style send/PDC control in later phases).
- Predictive multi-track disk streaming in Phase 1 (decoded one-shot drum/instrument samples live in immutable heap-allocated `SampleBuffer` objects shared safely via reference-counted pointer handoff).
- Hosting third-party CLAP/VST3/LV2 binaries, out-of-process plugin IPC, or time-stretching DSP in Phase 1.

## Decisions

### 1. C++20 + Selective JUCE 8 Modules (Custom RT Engine Underneath)
- **Decision**: Use CMake + C++20 with selective JUCE 8 modules (`juce_audio_devices` for PipeWire/ALSA/JACK/ASIO/WASAPI + hardware MIDI, `juce_audio_formats` for off-thread WAV/FLAC/AIFF decoding, and `juce_gui_basics` for cross-platform 2D windowing/rendering), pinned via CMake `FetchContent` to **JUCE `8.0.6`** (note: JUCE git tags have no `v` prefix; allow `-DLEEOS_JUCE_DIR=<path>` local override) and **Catch2 `v3.7.1`**, with Linux-safe compile definitions `JUCE_WEB_BROWSER=0`, `JUCE_USE_CURL=0`, and `JUCE_DISPLAY_SPLASH_SCREEN=0` so unused WebKit/cURL system headers are never required. Implement the audio engine, transport clock, Channel Rack voices, and Mixer DAG in pure standard C++20 (`src/engine/`).
- **Rationale**: Eliminates months of cross-platform audio driver and future VST3/X11/HWND plugin windowing boilerplate (where pure Rust ecosystems currently struggle) while keeping our real-time audio path lean, dependency-light, and trivially testable headlessly without spinning up a GUI.
- **Alternatives considered**:
  - *Pure Rust (`cpal` + `clack-host` + `egui`/`iced`)*: Strong compile-time concurrency safety, but high long-term friction when hosting third-party VST3 plugins and embedding X11/Win32 child plugin GUIs across Linux and Windows.
  - *Full Tracktion Engine or `juce::AudioProcessorGraph`*: Tracktion assumes a linear track paradigm rather than FL Studio's decoupled Pattern/Channel-Rack/Mixer triad; `AudioProcessorGraph` obscures custom sub-block CLAP event slicing and PDC control needed later.

### 2. Three-Thread Concurrency & RCU-Style Lock-Free Graph/State Swapping
- **Decision**: Partition runtime execution across three thread roles connected solely by lock-free primitives:
  1. **UI / Main Thread**: Owns canonical mutable `ProjectModel`, handles Vim/mouse input, compiles updated immutable `CompiledAudioPlan` snapshots when routing/channels change, and drains the Trash SPSC queue on a 30–60 Hz timer to deallocate retired snapshots/samples.
  2. **Background Worker Thread**: Decodes audio files (`SampleLoader`) into immutable ` std::shared_ptr<const SampleData>` buffers off-thread and posts completion back to the UI thread.
  3. **Real-Time Audio Thread**: Drains a pre-allocated lock-free **UI->Audio SPSC Command Queue** (for step bitmask updates, live note triggers, transport commands, and `CompiledAudioPlan*` pointer swaps), pushes retired pointers to an **Audio->UI SPSC Trash Queue**, reads scalar controls (`gain`, `pan`, `bpm`, `mute/solo`) via `std::atomic<float/bool>` (with 1-pole parameter smoothing on gain/pan), and writes playhead/peak meter values to atomics.
- **Strict Raw-Pointer + UI `livePool_` Ownership Contract (Zero RT Deallocation)**:
  - `SpscQueue<T, Capacity>` enforces `static_assert(std::is_trivially_copyable_v<T>)` and power-of-two `Capacity` — **never** place `std::shared_ptr`, `std::unique_ptr`, `std::string`, or `std::vector` inside SPSC messages, as dropping a last reference on the audio thread would invoke `operator delete` and fail RADSan.
  - `ProjectState` (UI thread) retains owning `std::shared_ptr<const SampleData>` and `std::unique_ptr<CompiledAudioPlan>` instances inside UI-thread `liveSamples_` / `livePlans_` pools and sends **non-owning raw pointers** (`const SampleData*`, `CompiledAudioPlan*`) across `SpscQueue<AudioCommand, 1024>`.
  - When `AudioEngine::processBlock()` swaps out an active `CompiledAudioPlan*` or channel `const SampleData*`, it pushes `RetiredPtr{RetiredKind, const void*}` into `SpscQueue<RetiredPtr, 256>` (`TrashQ`). `ProjectState::reapTrashQueue()` pops `TrashQ` on the UI thread and removes the matching entry from `livePlans_` / `liveSamples_`, guaranteeing 100% of deallocations happen off the real-time thread.
- **Fixed Compile-Time Real-Time Capacities (`src/engine/EngineConstants.h`)**:
  - `kMaxChannels = 32`, `kMaxSteps = 64` (stored per channel as a `uint64_t` step bitmask; default pattern length = `16`), `kMaxVoicesPerChannel = 16`, `kNumMixerInserts = 16` (`1..16` plus `0` = Master Bus -> `kNumMixerNodes = 17`), `kDefaultMaxBlockSize = 4096`, `kCommandQueueCapacity = 1024`, `kMidiQueueCapacity = 1024`, `kTrashQueueCapacity = 256`.

```text
+--------------------+   Async File Decode   +-----------------------+
| Background Loader  | <-------------------> |   UI / Main Thread    |
| (WAV/FLAC -> RAM)  |                       | (Model + Vim Engine)  |
+--------------------+                       +-----------+-----------+
                                                         |        ^
                                    SPSC Command Queue   |        | SPSC Trash Queue (GC)
                                  (Plan*, Steps, Notes)  v        | + Atomic Meters/Clock
                                             +-----------+-----------+
                                             | Real-Time Audio Thread|
                                             | (960 PPQN + DAG DSP)  |
                                             +-----------------------+
```

- **Rationale**: Wait-free/lock-free SPSC ring buffers (`alignas(64)` cache-line padded head/tail indices) guarantee `O(1)` bounded work on the audio thread and zero priority inversion.
- **Alternatives considered**:
  - *`std::mutex` / `std::shared_mutex` try-locks*: Risk subtle priority inversion and missed updates when contended.

### 3. 960 PPQN Transport Clock, Pitch Interpolation & Sub-Buffer Event Accuracy
- **Decision**: Track musical position in double-precision ticks at **960 PPQN** (`240` ticks per 16th-note step). During each `N`-sample callback, compute exact sample offsets `[0, N)` for any 16th-note step boundaries crossed within `[currentTick, nextTick)` and trigger voices at that exact sample index within the buffer.
  - **Sample-Rate & Semitone Pitch Ratio**: With root note `C4 = MIDI 60`, each `SamplerVoice` advances its fractional read cursor by `phaseIncrement = (sampleData.sampleRate / engineSampleRate) * std::exp2(((midiNote + channelPitchSemitones) - 60.0) / 12.0)` per output frame using linear interpolation between `frame[idx]` and `frame[idx + 1]` (mono `SampleData` duplicates channel 0 to L/R; stereo maps 0->L, 1->R).
  - **`Cut Self` Micro-Fade Formula**: For `Cut Self` channels, triggering a new voice transitions any active voice on that channel into `State::Choking` over `chokeSamples = std::max(1, static_cast<int>(std::round(0.003 * engineSampleRate)))` (`3 ms`, e.g., `144` samples @ 48 kHz) scaled by raised-cosine gain `0.5f * (1.0f + std::cos(pi * progress))` (`progress` in `[0.0f, 1.0f]`) rather than hard-zeroing at sample 0.
- **Rationale**: Buffer-quantized sequencers jitter audibly at larger buffer sizes (e.g., 512 samples ≈ 10.7 ms); sample-offset event triggering establishes the exact event model CLAP plugins expect in Phase 2, and a micro-fade choke prevents zero-crossing clicks on 808 subs.
- **Alternatives considered**:
  - *Tick-once-per-buffer sequencing*: Simpler, but introduces unacceptable timing jitter above 128-sample buffer sizes.

### 4. Topological Mixer DAG Compiler, Longest-Path PDC & Pre-Allocated Buffers
- **Decision**: Represent every Mixer Insert (`01..N`, defaulting to 16 inserts in Phase 1, configurable) and the `Master Bus` as nodes in a DAG compiled on the UI thread via Kahn's algorithm (producing a flat topological execution array and rejecting cycles in `O(V + E)`), immediately followed by an `O(V + E)` forward longest-latency-path pass for Plugin Delay Compensation (PDC):
  - Every node exposes `ownLatencySamples()` (`0` for native samplers, arbitrary `N >= 0` for lookahead/plugin processors or test fixtures).
  - In topological order, for each directed edge `u -> v`, compute `branchEnd(u) = maxArrival[u] + ownLatency[u]` and `maxArrival[v] = std::max(maxArrival[v], branchEnd(u))`.
  - Any incoming edge `u -> v` where `branchEnd(u) < maxArrival[v]` is assigned `compDelay(u -> v) = maxArrival[v] - branchEnd(u)` samples and backed by a pre-allocated stereo circular delay line inside `CompiledAudioPlan` (allocated on the UI thread during plan compilation; zero buffer overhead when `compDelay == 0`).
  - Every `CompiledAudioPlan` also pre-allocates stereo 32-bit float scratch buffers (`maxBlockSize` samples) per node, and panning uses a -3 dB constant-power sine/cosine pan law with per-sample one-pole smoothing (~5–10 ms time constant) to prevent zipper noise.
- **Rationale**: Computing longest-path PDC and pre-allocating circular delay lines inside `CompiledAudioPlan` in Phase 1 keeps `processBlock` 100% linear and allocation-free while guaranteeing Phase 2 CLAP/VST3 lookahead plugins align sample-accurately without retrofitting the mixer graph.

### 5. Unified `ModalInputRouter`, Canonical Keymap & `CommandParser` Grammar
- **Decision**: Implement a pure C++ `ModalInputRouter` state machine (`Normal`, `InsertStep`, `PlayQwerty`, `Visual`, `CommandBar`) independent of JUCE widgets, outputting typed `ProjectCommand` structs (`MoveCursor`, `ToggleStep`, `SetStep`, `YankSelection`, `PasteSteps`, `SetChannelInsert`, `RouteMixerNode`, `SetFaderDb`, `SetPan`, `ToggleMute`, `ToggleSolo`, `SetCutSelf`, `SetBpm`, `SetPatternLength`, `AddChannel`, `LoadSample`, `TogglePlay`, `FocusPane`, `TriggerLiveNote`, `Quit`). Mouse clicks/drags on JUCE components emit the exact same `ProjectCommand` structs rather than mutating state ad hoc.
- **Canonical Keymap Table (Conflict-Free Defaults)**:
  - **Global / Cross-Mode**: `Escape` always returns immediately to `Normal` mode (clearing pending counts/selection/command text and releasing held QWERTY notes); `Space` toggles Transport Play/Stop in `Normal`, `Visual`, and `PlayQwerty`; `Ctrl-w h` focuses `ChannelRackPane`, `Ctrl-w l` focuses `MixerPane`, and `Ctrl-w w` toggles between panes.
  - **Mode Entry from `Normal`**: `i` -> `InsertStep`; `P` (`Shift+P`, keeping lowercase `p` strictly for Paste) -> `PlayQwerty`; `v` -> `Visual` (anchors rectangular `[channel, step]` selection); `:` -> `CommandBar`.
  - **`Normal` Mode Motions & Operators**:
    - `[count]h` / `[count]l`: Moves step cursor left/right in `ChannelRackPane` (`[0, patternLength - 1]`) or strip cursor left/right in `MixerPane` (Inserts `1..16`, Master `0`).
    - `[count]j` / `[count]k`: Moves channel cursor down/up in `ChannelRackPane` (`[0, numChannels - 1]`) or nudges selected strip gain `-0.5 dB * count` / `+0.5 dB * count` in `MixerPane` (clamped `[-60.0f, +6.0f]` dB; `-60.0f` dB maps to `0.0f` linear silence).
    - `Enter`: Toggles step at cursor (`ChannelRackPane`); `x`: Clears step at cursor; `[count]p`: Pastes yanked rectangular step block `count` consecutive times from cursor (clamped to grid bounds).
    - `m` / `s`: Toggles Mute / Solo on focused Channel or Mixer Strip; `c`: Toggles `Cut Self` on focused Channel.
    - `-` / `=` (`+`): Nudges gain `-0.5 dB * count` / `+0.5 dB * count`; `[` / `]`: Nudges pan `-0.05f * count` / `+0.05f * count` (`[-1.0f, +1.0f]`); `<` / `>`: Cycles focused Channel's target Mixer Insert (`0=Master, 1..16`).
  - **`InsertStep` Mode**: `h/j/k/l` moves cursor; `Space` or `Enter` toggles step at cursor and advances 1 step right (wrapping at `patternLength`); `x` clears step.
  - **`Visual` Mode**: `[count]h/j/k/l` resizes rectangular channel×step selection; `y` copies selection to yank register and returns to `Normal`; `d` or `x` clears selected steps and returns to `Normal`.
  - **`PlayQwerty` Mode**: 2-row chromatic tracker layout triggering the focused channel — lower row `z s x d c v g b h n j m ,` -> MIDI `60..72` (`C4..C5`), upper row `q 2 w 3 e r 5 t 6 y 7 u i` -> MIDI `72..84` (`C5..C6`).
- **Canonical `:` Ex-Command Grammar (1-based channel `1..N` & insert `1..16` indices; `0` or `master` for Master Bus)**:
  - `:bpm <float>` (`[20.0, 999.0]`), `:steps <int>` (`[1, 64]`, default `16`), `:add [name]` (up to `32` channels; defaults to `"Ch <N>"`), `:load <ch> <path>` (supports quoted or unquoted path), `:route <ch> <ins|master>` (channel -> insert/master) and `:route ins<U> <ins<V>|master>` (insert -> insert/master DAG edge), `:vol <ch|ins<N>|master> <dB>` (`[-60.0, +6.0]`), `:pan <ch|ins<N>|master> <val>` (`[-1.0, +1.0]`), `:cutself <ch> [on|off|toggle]` (default `toggle`), `:q` (quit). Malformed or out-of-range inputs never throw; they surface an error string in `StatuslineBar` and return to `Normal`.
- **Rationale**: Makes the entire Vim grammar (counts `4l`, visual yank/paste `y3p`, pane navigation `Ctrl-w hjkl`, `:bpm 142`, `:load 1 kick.wav`) unit-testable in milliseconds without a display server, while guaranteeing 100% mouse/keyboard parity and preparing cleanly for Phase 1.5/2's undo stack and `/` fuzzy palette.
- **Hardware MIDI separation**: Hardware MIDI callbacks (`juce::MidiInputCallback`) push incoming `NoteOn`/`NoteOff` events directly into a dedicated lock-free **MIDI->Audio SPSC Queue** targeting the currently armed/focused channel, bypassing the UI modal key router entirely so external MIDI controllers work with lowest latency across every Vim mode.

### 6. Directory & Build Structure
- **Decision**:
  - `CMakeLists.txt` (fetches/links JUCE 8 + Catch2; defines `leeos_engine` headless static lib, `leeos_daw` GUI executable, and `leeos_tests` CTest suite with an optional `-DLEEOS_ENABLE_RADSAN=ON` preset for Clang 19+/20+).
  - `src/engine/` — SPSC queues, atomic smoothers, 960 PPQN clock, `SampleData` & `SamplerVoicePool` (polyphonic + `Cut Self` micro-fade), `MixerDag` & `CompiledAudioPlan`, `AudioEngine`.
  - `src/model/` — `ProjectState` (including `liveSamples_`/`livePlans_` ownership pools + `reapTrashQueue()`), `Pattern`, `Channel`, `MixerStripModel`, `ModalInputRouter`, `CommandParser` (`:bpm`, `:steps`, `:add`, `:load`, `:route`, `:vol`, `:pan`, `:cutself`, `:q`).
  - `src/ui/` — `WorkspaceComponent` (docked split panes), `TransportBar`, `ChannelRackPane`, `MixerPane`, `StatuslineBar`, dark theme palette matching the Penpot wireframes.
  - `tests/` — `HeadlessSessionRunner` full-system test harness plus headless deterministic unit, integration, fuzz, system soak, and golden-render null-test suites covering SPSC queues, 960 PPQN sample-accurate step offsets, `Cut Self` click-free choking, DAG cycle detection, longest-path PDC alignment & pan law math, and Vim motion/count/visual-yank-paste sequences.

### 7. Design-for-Testability Seams & 5-Tier Verification Architecture
- **Decision**: Architect every module boundary with explicit unit-test and headless system-test seams so 100% of engine, model, and input behavior is verifiable automatically without physical speakers, MIDI controllers, or an interactive desktop session:
  1. **Unit-Test Seams (Hardware & Thread Decoupling)**:
     - Zero global singletons; all DSP (`TransportClock`, `SamplerVoicePool`, `MixerDag`, `OnePoleSmoother`) and model components (`ModalInputRouter`, `CommandParser`, `ProjectState`) take explicit configuration/inputs and run purely in memory.
     - `DeviceController` depends on an injectable audio/MIDI device interface (wrapping `juce::AudioDeviceManager` in production and a deterministic mock backend in tests) to test startup failures and mid-session device disconnects cleanly.
     - `SampleLoader` accepts an injectable/controllable decode executor so unit and system tests can pump async file decoding deterministically without flaky `sleep()` waits.
  2. **System-Test Seam (`HeadlessSessionRunner`)**:
     - Assembles the real `ModalInputRouter` -> `CommandParser` -> `ProjectState` -> `SampleLoader` -> SPSC Command/MIDI/Trash queues -> `AudioEngine` pipeline into a single scriptable driver that steps faster-than-real-time across arbitrary or dynamically changing buffer sizes (`64`, `127`, `128`, `512`, `2048`), capturing the rendered stereo waveform, `EngineTelemetry`, and allocation/sanitizer counters.
  3. **5-Tier Verification & Sanitizer Matrix**:
     - **Unit**: Dirac impulse (`[1.0f, 0.0f, ...]`) proofs for 960 PPQN sub-buffer offsets and `0`-vs-`N`-sample PDC phase alignment; max first-derivative (`|x[n] - x[n-1]|`) waveform continuity bounds proving zero-click `Cut Self` choking and zipper-free smoothing; pan-law (`L^2 + R^2 == 1.0`) and `> 0 dBFS` headroom recovery math; table-driven Vim grammar tests + 100,000-keystroke randomized fuzzing on `ModalInputRouter` / `CommandParser`.
     - **Sanitizers**: CMake options/presets for **RADSan** (`-fsanitize=realtime` + fallback thread-local `operator new`/`delete` RT trap), **TSan** (`-fsanitize=thread` proving lock-free SPSC and atomic memory ordering under multi-threaded stress), and **ASan + UBSan** (`-fsanitize=address,undefined` proving bounds safety, leak-free `TrashQ` reclamation, and finite non-`NaN`/`Inf` audio output).
     - **Integration**: Keyboard-vs-mouse `ProjectCommand` equivalence tests, concurrent `CompiledAudioPlan*` hot-swapping + cycle-rejection recovery + `reapTrashQueue()` leak checks, and always-live hardware MIDI bypass across all 5 Vim modes.
     - **System**: Accelerated multi-minute session soak tests sweeping BPM, reloading samples, editing steps, and resizing callback blocks (`prepareToPlay` `64 -> 2048 -> 127`), plus an offscreen headless `WorkspaceComponent` smoke test verifying top-level `Esc`/`Tab`/`Ctrl-w` key interception and mock device disconnect handling.
     - **Regression**: Deterministic **Golden Audio Render Null-Test** comparing a scripted multi-channel beat session render against a reference buffer (`max(|actual[i] - golden[i]|) < 1e-6f`, `< -120 dBFS` residual) so future Phase 2/3 changes never silently alter Phase 1 timing or DSP.
- **Rationale**: Designing test seams after writing real-time C++/JUCE code leads to untestable UI/driver tangles; baking `HeadlessSessionRunner`, injectable hardware boundaries, golden null-tests, and all three sanitizer families into Phase 1 makes regressions and real-time bugs deterministic one-command failures.

## Risks / Trade-offs

- **[Risk] Initial CMake + JUCE fetch/build time on clean setups** → Mitigation: Pin a specific JUCE 8 release tag via CMake `FetchContent` (with support for a local `JUCE_DIR` cache override) and keep `leeos_engine` independent of `juce_gui_basics` so core engine + Vim state tests compile in seconds.
- **[Risk] JUCE focus management intercepting `Escape`, `Tab`, or `Ctrl-w` before the Vim router** → Mitigation: Install a top-level key listener / custom `keyPressed` handler on `WorkspaceComponent` that routes all keystrokes through `ModalInputRouter` first (except when the `:` CommandBar text input has active focus, where `Escape` and `Enter` return to `Normal` mode).
- **[Risk] Audio buffer size changes (`prepareToPlay` called with larger `samplesPerBlock` than pre-allocated)** → Mitigation: Allocate node scratch buffers to `std::max(deviceMaxBlockSize, 4096)` during `prepareToPlay` (off the real-time callback) and clamp/slice inside `processBlock` if a driver ever passes an oversized block so the audio callback never reallocates.
- **[Risk] RADSan availability varies by local compiler version** → Mitigation: Gate `-fsanitize=realtime` behind a CMake option (`LEEOS_ENABLE_RADSAN`) auto-detected for Clang 19+, supplemented by deterministic allocation-counter hooks in unit tests when building with older Clang or GCC.

## Open Questions

- **Keybinding ergonomics beyond core Vim primitives**: Once Phase 1 is playable, we expect to iterate on secondary bindings (e.g., quickest normal-mode chord for fine vs. coarse fader nudges and `Cut Self` toggling) based on hands-on beatmaking feel without changing core architecture.
