# Tasks

## 1. Real-Time STFT Phase-Vocoder `Stretch` Engine

- [x] 1.1 Implement pre-allocated C++20 `StftStretcher` (`src/engine/StftStretcher.h/.cpp` with in-place radix-2 FFT, Hann overlap-add, RAM read-ahead for 0 ms effective clip latency, independent stretch ratio `0.25x..4.0x`, and pitch shift `-24..+24` semitones), verifying unit tests in `tests/test_stft_stretch.cpp` for pitch invariance under `1.5x` time-stretch, pitch-shift accuracy under `+7` semitones, 0 ms onset alignment, finite samples, and zero RT heap allocations under `RtAllocGuard` + RADSan.

## 2. Parallel Pre/Post Mixer Sends & Auxiliary Sidechain Routing

- [x] 2.1 Extend `MixerEdgeSpec`, `CompiledEdge`, `MixerDag`, `CompiledAudioPlan`, `IPluginNode` (optional sidechain stereo pointers), and `TestPluginNode` (deterministic sidechain ducker in Effect mode) to support weighted parallel `PreFader` and `PostFader` sends plus zero-bleed `Sidechain` routing with full longest-path PDC alignment and cycle rejection, verifying unit tests in `tests/test_mixer_sends_and_sidechain.cpp` for pre- vs. post-fader gain independence, parallel `0`-sample dry vs. `512`-sample wet send PDC impulse alignment, sidechain ducking without main-bus bleed, and zero RT allocations.

## 3. Multi-Pattern Bank, Playlist Timeline & Song-Mode RT Evaluation

- [x] 3.1 Implement `PatternData`, `PlaylistClip` (`Pattern`, `Audio` with Stretch parameters, `Automation` with piecewise-linear breakpoints), `PlaylistModel`, and immutable `CompiledPlaylistPlan` compilation (`src/model/Playlist.h/.cpp`), verifying deterministic unit tests in `tests/test_playlist.cpp` for multi-pattern banks, clip placement/slicing/trimming/Visual yank-paste, and automation breakpoint interpolation.
- [x] 3.2 Extend `TransportClock`, `AudioTypes`, and `AudioEngine` to support `TransportMode::Pattern` vs. `TransportMode::Song`, atomic `SwapPlaylistPlan` (retiring replaced plans via `TrashQ`), concurrent Pattern clip + in-RAM Audio clip (including live BPM-locked `StftStretcher`) + Automation clip evaluation at exact 960 PPQN offsets, verifying integration tests in `tests/test_playlist_engine.cpp` with zero RT allocations under `RtAllocGuard` and zero regressions on Phase 1 & Phase 2 golden fixtures.

## 4. Armed Live Audio Input Recording & Offline WAV Export

- [x] 4.1 Implement `AudioRecorder` (`src/engine/AudioRecorder.h/.cpp` with pre-allocated stereo SPSC ring buffer, atomic overrun counter, injectable background disk-writer / `ManualRecordingPump`, and WAV file output) and extend `DeviceController` / `IAudioDeviceBackend` / `AudioEngine::processBlockWithInput(...)` to capture hardware audio inputs, verifying unit & integration tests in `tests/test_recording_and_export.cpp` for wait-free zero-allocation capture, overrun accounting, WAV file integrity, and auto-import as a Playlist Audio clip.
- [x] 4.2 Implement `OfflineExporter` (`src/engine/OfflineExporter.h/.cpp`) supporting deterministic faster-than-real-time bounce to 32-bit IEEE float stereo WAV (`32f`) and 16-bit signed PCM stereo WAV with deterministic TPDF dithering (`16b`) including PDC latency tail flush, verifying in `tests/test_recording_and_export.cpp` that 32f WAV export nulls `< -120 dBFS` against headless live render and 16b TPDF WAV produces valid PCM output with expected dither floor.

## 5. ProjectState, Schema v2 Serialization, Undo/Redo & Phase 3 Vim Grammar

- [x] 5.1 Extend `ProjectState`, `UndoStack`, and `ProjectSerializer` (`schemaVersion: 2` with automatic `schemaVersion: 1` backward-compatible migration) to manage multi-pattern banks, Playlist tracks/clips, Stretch settings, Mixer parallel sends/sidechain, armed recording takes, and offline export, verifying multi-step undo/redo, `v1` migration, and `v2` save → reload → `< -120 dBFS` Song audio null-test in `tests/test_phase3_model.cpp`.
- [x] 5.2 Extend `ProjectCommand`, `CommandParser`, and `ModalInputRouter` with `FocusedPane::Playlist`, `ga` (toggle Playlist), `Ctrl-t` (Pattern/Song mode toggle), Playlist `Normal`/`Visual` motions & operators (`Enter`, `x`, `m`, `S` slice, `<`/`>`, `v`/`y`/`d`/`p`), and Ex-commands (`:pat`, `:mode`, `:playlist`, `:clip`, `:auto`, `:stretch`, `:send`, `:sidechain`, `:arm`, `:rec`, `:export`), verifying table-driven parser/router tests and a 100,000-keystroke fuzz test across all 5 panes in `tests/test_phase3_model.cpp`.

## 6. Docked `PlaylistPane` UI, Transport/Mixer Updates & Wiki Documentation

- [x] 6.1 Implement `PlaylistPane` (`src/ui/PlaylistPane.h/.cpp` rendering tracks, bar grid, Pattern/Audio/Automation clips, playhead, Vim cursor, Visual selection, and mouse click-to-place parity), update `TransportBar` (Pattern/Song badge + active pattern selector + Rec indicator), `MixerPane` (send/arm indicators), `StatuslineBar`, and `WorkspaceComponent`, verifying offscreen headless UI smoke tests (Playlist rendering, `ga`/`Ctrl-t` routing, and mouse-to-Vim Playlist parity) pass in `tests/test_ui_smoke.cpp`.
- [x] 6.2 Update `README.md` and `docs/wiki/` (`Home.md`, `Getting-Started.md`, `Modes-and-Keybindings.md`, `Ex-Commands-Reference.md`, `Mixer-and-Signal-Flow.md`, plus new `Playlist-and-Stretch.md` and `Recording-and-Export.md` using Mermaid diagrams only) to document all Phase 3 workflows, keybindings, and Ex-commands clearly for new users.

## 7. Phase 3 System Soak, Golden Null-Test & Full 4-Build Sanitizer Matrix

- [x] 7.1 Extend `HeadlessSessionRunner` with Phase 3 Song/Playlist, Stretch, parallel send/sidechain, synthetic input recording, and offline export helpers, and run an accelerated 2-minute Phase 3 Song soak test (`tests/test_phase3_soak.cpp`) combining multi-pattern clips, live BPM-locked STFT-stretched Audio clips, Automation sweeps, 512-sample parallel Send PDC + sidechain ducking, armed recording, Undo/Redo, `v2` Save/Reload, and dynamic block sizes under `RtAllocGuard` and `assertBufferFinite`.
- [x] 7.2 Add a deterministic Phase 3 Golden Audio Render Null-Test (`tests/test_phase3_golden.cpp`, `tests/golden/phase3_reference.bin`, `< -120 dBFS` residual across variable block sizes) while keeping Phase 1 (`phase1_reference.bin`) and Phase 2 (`phase2_reference.bin`) golden fixtures green, and verify 100% of `ctest` suites and `openspec validate --strict` pass across `default`, `radsan`, `asan-ubsan`, and `tsan` builds.
