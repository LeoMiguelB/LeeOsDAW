# Tasks

## 1. Build System & Real-Time Safety Scaffolding

- [x] 1.1 Create `CMakeLists.txt` with C++20 configuration, `FetchContent` pinned to JUCE `8.0.6` (`juce_audio_devices`, `juce_audio_formats`, `juce_gui_basics`, with `-DLEEOS_JUCE_DIR` override and `JUCE_WEB_BROWSER=0`, `JUCE_USE_CURL=0`, `JUCE_DISPLAY_SPLASH_SCREEN=0`) and Catch2 `v3.7.1`, and targets `leeos_engine` (headless static library without `juce_gui_basics`), `leeos_daw` (GUI executable), and `leeos_tests` (CTest executable), verifying `cmake -B build && cmake --build build` succeeds on Linux.
- [x] 1.2 Add CMake sanitizer options/presets for `-DLEEOS_ENABLE_RADSAN=ON` (auto-detecting Clang `-fsanitize=realtime`), `-DLEEOS_ENABLE_ASAN_UBSAN=ON` (`-fsanitize=address,undefined`), and `-DLEEOS_ENABLE_TSAN=ON` (`-fsanitize=thread`), plus a thread-local real-time allocation-trap helper and finite-sample (`!isnan && !isinf`) buffer verifier, verifying `ctest --test-dir build --output-on-failure` passes smoke checks with zero real-time heap allocations.

## 2. Lock-Free Primitives & 960 PPQN Transport Clock

- [x] 2.1 Implement fixed engine constants (`src/engine/EngineConstants.h`), cache-line-aligned lock-free SPSC ring queue (`src/engine/SpscQueue.h`, enforcing `std::is_trivially_copyable_v<T>` and power-of-two capacity), and one-pole scalar parameter smoother (`src/engine/OnePoleSmoother.h`), verifying multi-threaded producer/consumer hammer tests (including under TSan) and monotonic step-response smoothing unit tests pass in `leeos_tests`.
- [x] 2.2 Implement the 960 PPQN musical transport clock (`src/engine/TransportClock.h/.cpp`) supporting play/stop, loop bar wrapping, live BPM updates, and sub-buffer sample-offset calculation for 16th-note step crossings, verifying deterministic Dirac-impulse timing unit tests across power-of-two and prime/odd block sizes (`64`, `127`, `128`, `512`, `1024`) and mid-playback BPM changes.
- [x] 2.3 Implement atomic playhead and callback CPU-load telemetry publishing (`src/engine/EngineTelemetry.h`), verifying lock-free atomic status (`is_always_lock_free` / `is_lock_free`) and telemetry updates in `leeos_tests`.

## 3. In-RAM Sampler Voices & Channel Rack Engine

- [x] 3.1 Implement immutable `SampleData` buffers and asynchronous off-thread audio file decoding (`src/engine/SampleLoader.h/.cpp`) for WAV/FLAC/AIFF files with error reporting for missing or invalid files, verifying valid decode and graceful error-handling unit tests pass without modifying source files on disk.
- [x] 3.2 Implement `SamplerVoicePool` (`src/engine/SamplerVoicePool.h/.cpp`) supporting polyphonic sample-rate-compensated pitched playback (`(sampleRate / engineRate) * exp2((note - 60) / 12.0)` with linear interpolation), per-channel gain/pan/mute/solo, and `Cut Self` monophonic choking with a 3 ms raised-cosine micro-fade ramp, verifying voice overlap, pitch ratio accuracy across mismatched sample rates (44.1 kHz -> 48 kHz), and zero-click `Cut Self` first-derivative waveform continuity tests in `leeos_tests`.
- [x] 3.3 Implement real-time pattern step evaluation connecting `TransportClock` step boundaries and incoming live MIDI/QWERTY note events to `SamplerVoicePool` triggers at exact sample offsets, verifying live step toggle and live note trigger unit tests pass.

## 4. Topological Mixer DAG, Longest-Path PDC & Constant-Power Summing

- [x] 4.1 Implement the Mixer DAG compiler (`src/engine/MixerDag.h/.cpp`) using Kahn's topological sort with cycle detection and pre-allocated stereo 32-bit float scratch buffers inside `CompiledAudioPlan`, verifying multi-insert summing order and cycle-rejection unit tests pass in `leeos_tests`.
- [x] 4.2 Implement the `O(V + E)` longest-latency-path calculation and pre-allocated circular compensation delay lines in `MixerDag` / `CompiledAudioPlan`, verifying in `leeos_tests` that an impulse split across a 0-sample path and a mock 512-sample latency node arrives at the Master Bus on the exact same sample index (and adds 0 samples of delay when all nodes report 0 latency).
- [x] 4.3 Implement mixer insert strip and Master Bus DSP processing (fader gain, -3 dB constant-power sine/cosine pan law with smoothing, mute/solo bus propagation, 32-bit float internal headroom above 0 dBFS, and atomic stereo peak meters), verifying pan-law loudness consistency, unclipped >0 dBFS intermediate summing, solo isolation, and peak-meter unit tests pass.
- [x] 4.4 Wire `AudioEngine` (`src/engine/AudioEngine.h/.cpp`) to drain the UI->Audio SPSC command queue, hot-swap `CompiledAudioPlan*` snapshots at callback start, push retired plans/samples onto the Audio->UI SPSC trash queue, and execute the topological PDC-compensated plan, verifying zero-allocation hot-swap tests pass under RADSan / allocation traps.

## 5. Project Model & Modal Vim Input Router

- [x] 5.1 Implement canonical UI-thread `ProjectState` (`src/model/ProjectState.h/.cpp`) holding the active `Pattern` (`uint64_t` step bitmasks), `Channel` list, `MixerStripModel` routing/controls, `liveSamples_`/`livePlans_` ownership pools (passing non-owning raw pointers across `SpscQueue` and freeing retired pointers in `reapTrashQueue()`), and typed `ProjectCommand` mutation dispatcher, verifying model mutations emit expected SPSC commands, rebuild `CompiledAudioPlan` snapshots, and reclaim retired pointers without RT deallocation in `leeos_tests`.
- [x] 5.2 Implement `ModalInputRouter` and `CommandParser` (`src/model/ModalInputRouter.h/.cpp`, `src/model/CommandParser.h/.cpp`) implementing the canonical keymap (`Normal`, `i`=`InsertStep`, `P`=`PlayQwerty` 2-row tracker notes, `v`=`Visual`, `:`=`CommandBar`, `Space`=transport, `Ctrl-w h/l/w`=panes) and 1-based Ex-command grammar (`:bpm`, `:steps`, `:add`, `:load`, `:route`, `:vol`, `:pan`, `:cutself`, `:q`), verifying headless keystroke-sequence unit tests and a 100,000-keystroke randomized fuzz test cover mode isolation, cursor bounds, counts, invalid commands, and visual yank/paste.

## 6. Docked JUCE Workspace UI & Hardware Audio/MIDI Wiring

- [x] 6.1 Implement hardware audio output and always-live external MIDI input management (`src/engine/DeviceController.h/.cpp`) behind an injectable audio/MIDI backend seam wrapping `juce::AudioDeviceManager` and lock-free MIDI->Audio SPSC event forwarding with graceful device-disconnect reporting, verifying clean startup/teardown and deterministic mock-backend disconnect/failure unit tests.
- [x] 6.2 Implement the docked single-window dark-theme workspace (`src/ui/WorkspaceComponent`, `TransportBar`, `ChannelRackPane`, `MixerPane`, and `StatuslineBar`) with top-level key interception into `ModalInputRouter` and full mouse click/drag parity emitting `ProjectCommand` actions, verifying `leeos_daw` builds and passes an offscreen headless UI smoke test proving `Esc`/`Tab`/`Ctrl-w` key routing and mouse-to-Vim `ProjectCommand` equivalence.

## 7. System Soak, Golden Regression & Sanitizer Verification

- [x] 7.1 Implement `HeadlessSessionRunner` (`tests/HeadlessSessionRunner.h/.cpp`) wiring the full `ModalInputRouter` -> `ProjectState` -> controllable `SampleLoader` -> SPSC queues -> `AudioEngine` pipeline, and run an accelerated multi-minute system soak test (loading multi-channel drum/808 samples, scripting Vim pattern edits, toggling `Cut Self`, firing live MIDI notes across all Vim modes, sweeping BPM, dynamically resizing callback blocks `64 -> 2048 -> 127`, rejecting invalid routing cycles, and reassigning unequal-latency PDC paths) under RADSan / zero-allocation and finite-sample (`!isnan && !isinf`) guards.
- [x] 7.2 Implement a deterministic Golden Audio Render Null-Test regression suite (`max(|actual[i] - golden[i]|) < 1e-6f`, `< -120 dBFS` residual) over a reference multi-channel beat session and verify 100% of `ctest` suites and `openspec validate --strict` checks pass across `ASan+UBSan`, `TSan`, and `RADSan`/RT-trap builds.
