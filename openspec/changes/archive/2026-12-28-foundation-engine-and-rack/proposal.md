# Proposal

## Why

Existing DAWs like FL Studio offer a fast, decoupled beatmaking paradigm (Channel Rack, Patterns, Playlist, and Mixer), but suffer from floating-window sprawl, mouse-heavy context menus, and decades of stratified legacy bloat. LeeOsDAW needs a clean-slate, playable Phase 1 foundation ("Playable Beat Core") so we can immediately program and jam drum/sample patterns using modal Vim motions—while keeping mouse click-in parity and always-live hardware MIDI—and validate real-world ergonomics before layering third-party plugin hosting, Piano Roll, and Playlist stretching in later phases.

## What Changes

- Initialize a cross-platform **Modern C++20 + JUCE 8** CMake build system targeting **Linux first** (PipeWire/ALSA/JACK + X11) with platform-agnostic abstractions ready for **Windows** (ASIO/WASAPI + Win32), designed for testability from day one with headless unit/system test seams, sanitizer builds (**RADSan**, **TSan**, **ASan + UBSan**), and deterministic golden-render regression verification.
- Introduce a custom **lock-free 3-thread audio engine** separating the UI/Main Thread, Real-Time Audio Thread, and Background File/Loader Thread via Single-Producer Single-Consumer (SPSC) command/garbage-collection queues and atomic telemetry—never allocating memory, locking mutexes, or touching disk on the audio callback.
- Implement a **960 PPQN musical transport clock** driving sample-accurate step triggering across audio buffer boundaries (`Play`, `Stop`, BPM adjustment, loop bar length).
- Implement the **FL-style Channel Rack** for an active Pattern: 16-step sequencer (expandable step count), asynchronous in-RAM WAV/FLAC one-shot sampler channels with non-destructive file references, per-channel gain/pan, `"Cut Self"` monophonic voice choke (for 808s/hi-hats),always-live hardware MIDI triggering, and isolated QWERTY-jam triggering.
- Implement the foundational **Mixer DAG (Directed Acyclic Graph)**: fixed/configurable Insert strips + Master Bus with 32-bit float internal headroom, fader gain, constant-power pan law, mute/solo, atomic peak meters, cycle rejection, longest-latency-path Plugin Delay Compensation (PDC) with pre-allocated delay lines, and lock-free pointer swapping when routing changes.
- Implement the **Tiled Modal Vim Workspace Shell**: docked single-window split-pane UI (`Channel Rack` + `Mixer Strip / Inspector` + top transport bar + bottom Neovim-style statusline/command bar) supporting conflict-free modes (`NORMAL`, `INSERT/STEP`, `PLAY/QWERTY`, `VISUAL`, `:COMMAND`) with full mouse click-in parity.
- Provide explicit out-of-scope boundaries for Phase 1: third-party CLAP/VST3/LV2 plugin hosting, full Piano Roll note editing, multi-clip Playlist arrangement, real-time `Stretch` DSP, live armed audio recording, and offline file bounce are deferred to Phases 2 and 3.

## Capabilities

### New Capabilities
- `audio-engine`: Lock-free real-time 32-bit float audio engine, OS audio/MIDI device integration, SPSC UI-to-audio command and garbage-collection queues, 960 PPQN transport clock, and real-time safety invariants.
- `channel-rack`: Decoupled generator rack, pattern step sequencer, asynchronously loaded in-RAM one-shot sample channels (including `Cut Self` voice choking and mixer insert assignment), and live MIDI/QWERTY note triggering.
- `mixer-dag`: Directed Acyclic Graph audio mixer with topological execution, longest-latency-path Plugin Delay Compensation (PDC), insert channel strips (gain, constant-power pan law, mute/solo, lock-free peak metering), Master Bus summing, and atomic graph hot-swapping.
- `vim-workspace`: Docked split-pane DAW workspace, modal Vim input engine (`NORMAL`, `INSERT`, `PLAY`, `VISUAL`, `:COMMAND`) with motion/operator/count grammar, statusline telemetry, and full mouse click-in parity.

### Modified Capabilities
<!-- None: greenfield project initialization -->

## Impact

- **Build & Toolchain**: Introduces top-level `CMakeLists.txt`, C++20 source layout (`src/engine/`, `src/model/`, `src/ui/`, `tests/`), JUCE 8 dependency (`juce_audio_devices`, `juce_audio_formats`, `juce_gui_basics`), lock-free SPSC ring/queue primitives, a deterministic `HeadlessSessionRunner` full-system test harness, and Catch2/CTest targets across Clang `-fsanitize=realtime` (**RADSan**), **TSan**, **ASan + UBSan**, and golden-render null-cancellation regression suites.
- **Platform**: Runs natively on Linux (PipeWire/ALSA/JACK) in Phase 1 while isolating all OS audio, MIDI, and windowing calls behind JUCE/platform interfaces so Windows (ASIO/WASAPI) builds without architectural rework.
- **Downstream Phases**: Establishes the immutable/RCU-style audio graph swap contract and modal keymap router that Phase 2 (`CLAP/VST3 + Piano Roll + / Palette`) and Phase 3 (`Playlist + Real-Time Stretch + Armed Recording + Bounce`) plug directly into.
