# Tasks

## 1. Build System & Plugin SDK Scaffolding

- [x] 1.1 Update `CMakeLists.txt` to fetch official header-only **CLAP `1.2.2`** (`FetchContent` in shared `.deps/`), add the `leeos_plugins` static library linking `juce::juce_audio_processors` (`JUCE_PLUGINHOST_VST3=1`, `JUCE_PLUGINHOST_LV2=1`, `JUCE_PLUGINHOST_AU=0`), and add the standalone `leeos_plugin_scanner` executable target, verifying `cmake --preset default && cmake --build build -j` builds cleanly on Linux while keeping `leeos_engine` free of `juce_gui_basics`.

## 2. Unified `IPluginNode`, `TestPluginNode`, CLAP/VST3 Hosts & Out-of-Process Scanner

- [x] 2.1 Implement the unified `IPluginNode` interface (`src/engine/PluginNode.h`) and deterministic in-process `TestPluginNode` (`src/engine/TestPluginNode.h/.cpp` supporting Synth mode with pitch slide, Effect mode with configurable `ownLatencySamples`, normalized parameters, and binary state save/load), verifying unit tests for audio rendering, parameter updates, state round-trip, and zero RT heap allocations under `RtAllocGuard` + RADSan in `leeos_tests`.
- [x] 2.2 Implement native CLAP hosting (`src/engine/ClapPluginHost.h/.cpp` via CLAP `1.2.2` C SDK with pre-allocated event buffers and `clap_host_t` params/latency/state/gui callbacks) and JUCE VST3/LV2 hosting (`src/engine/JucePluginHost.h/.cpp` wrapping `juce::AudioPluginFormatManager`), verifying host initialization, graceful error reporting on missing/invalid plugin binaries, and clean lifecycle teardown in `leeos_tests`.
- [x] 2.3 Implement the standalone out-of-process `leeos_plugin_scanner` executable (`src/scanner/main.cpp`, including `--self-test-crash` and `--probe <path>`) and `PluginCatalog` (`src/model/PluginCatalog.h/.cpp`) behind injectable `IPluginScannerProcess` with persistent JSON cache and crash-quarantine blacklist, verifying deterministic mock-scanner tests AND a real subprocess crash-quarantine integration test in `leeos_tests`.

## 3. 960 PPQN Piano Roll, Immutable RT Note Schedule & FL-Style Slide

- [x] 3.1 Implement `PianoRollClip` / `PianoRollNote` (`src/model/PianoRoll.h/.cpp`) and immutable `CompiledNoteSchedule` compilation with note insert/delete/resize/move, velocity editing, Slide flag toggling, Visual Block yank/paste/transpose/quantize, verifying deterministic unit tests in `leeos_tests`.
- [x] 3.2 Extend `SamplerVoicePool`, `PatternEvaluator`, and `AudioEngine` to evaluate `CompiledNoteSchedule` (`NoteOn`, `NoteOff`, `SlideTarget`) at exact 960 PPQN sub-buffer sample offsets (overriding step bitmasks on channels with Piano Roll notes), implementing smooth semitone-linear FL-style Slide pitch glides in `SamplerVoicePool` and retiring replaced schedules via `TrashQ`, verifying sample-accurate chord timing, Slide pitch-curve accuracy, and zero RT allocations under `RtAllocGuard` + RADSan in `leeos_tests`.

## 4. Mixer Insert FX Chains, Live PDC & Instrument Plugin Wiring

- [x] 4.1 Extend `CompiledAudioPlan`, `MixerDag`, and `AudioEngine` to host an optional instrument `IPluginNode*` per channel and up to `8` ordered FX `IPluginNode*` slots per mixer insert/Master (with per-slot bypass and live `ownLatencySamples()` aggregation into longest-path PDC), retiring replaced plans and plugins exclusively via `TrashQ`, verifying in `leeos_tests` that a `512`-sample latency `TestPluginNode` FX on Insert 1 aligns sample-accurately with Insert 2 at Master and swaps/bypasses with zero RT allocations.
- [x] 4.2 Extend `ProjectState` (`livePlugins_`, `liveSchedules_`, `reapTrashQueue()`) to manage instrument/FX plugin loading, bypass/remove, headless parameter updates, Piano Roll mutations, and clean UI-thread retirement, verifying zero leaks and zero RT frees under `ASan+UBSan` and `RADSan` in `leeos_tests`.

## 5. Undo/Redo, JSON Project Persistence, `/` Fuzzy Palette & Extended Vim Grammar

- [x] 5.1 Implement bounded `UndoStack` (`src/model/UndoStack.h/.cpp`) integrated into `ProjectState` (`u` undo / `Ctrl-r` redo) and versioned JSON `ProjectSerializer` (`src/model/ProjectSerializer.h/.cpp` using `juce::JSON` for `:w [path]` and `:e <path>`), verifying multi-step undo/redo state+audio sync, corrupt/missing file preservation, and save -> reload -> `< -120 dBFS` identical audio null-test in `leeos_tests`.
- [x] 5.2 Implement `FuzzyMatcher` / `FuzzyPaletteModel` (`src/model/FuzzyPalette.h/.cpp`) indexing actions, scanned plugins, active plugin parameters, and browser samples, and extend `CommandParser` & `ModalInputRouter` with Phase 2 bindings (`/` palette, `u`/`Ctrl-r`, `gp`/`gb`/`go`, Piano Roll `Normal`/`Insert`/`Visual` motions & operators, and `:w`, `:e`, `:scan`, `:plugin`, `:fx`, `:bypass`, `:rmfx`, `:param`, `:pr`, `:browser`), verifying table-driven unit tests and an extended 100,000-keystroke randomized fuzz test across all panes/modes in `leeos_tests`.

## 6. Docked Phase 2 UI Panes, Pop-Out Plugin GUI & Wiki Docs

- [x] 6.1 Implement `PianoRollPane` (`src/ui/PianoRollPane.h/.cpp` with mouse draw/resize/drag/velocity parity), `BrowserPane` (`src/ui/BrowserPane.h/.cpp` with sample audition & plugin loading), `FuzzyPaletteOverlay` (`src/ui/FuzzyPaletteOverlay.h/.cpp`), and `PluginEditorWindow` (`src/ui/PluginEditorWindow.h/.cpp` with `[go]` pop-out and `Ctrl-Escape`/close focus-escape back to `WorkspaceComponent` in `Normal` mode), wiring them into `WorkspaceComponent` and `src/main.cpp` and verifying offscreen headless UI smoke tests (rendering, key interception, Piano Roll mouse-to-Vim parity, and fuzzy palette dispatch) pass in `leeos_tests`.
- [x] 6.2 Update `README.md` and `docs/wiki/` (`Home.md`, `Getting-Started.md`, `Modes-and-Keybindings.md`, `Ex-Commands-Reference.md`, `Mixer-and-Signal-Flow.md`, plus new `Piano-Roll.md` and `Plugins-and-Workflow.md` using Mermaid diagrams only) to document all Phase 2 features, keybindings, Ex-commands, and workflows accurately for new users.

## 7. Phase 2 System Soak, Golden Null-Test & Full Sanitizer Matrix

- [x] 7.1 Extend `HeadlessSessionRunner` with Phase 2 plugin/Piano Roll/save-load/fuzzy-palette helpers and run an accelerated 2-minute Phase 2 system soak test (`tests/test_phase2_soak.cpp`: Piano Roll chords + 808 Slide notes + Synth & 512-sample FX `TestPluginNode`s + live parameter tweaks + Undo/Redo + JSON save/reload + dynamic block sizes `64 -> 2048 -> 127`) under zero-allocation and finite-sample guards.
- [x] 7.2 Add a deterministic Phase 2 Golden Audio Render Null-Test (`tests/test_phase2_golden.cpp`, `tests/golden/phase2_reference.bin`, `< -120 dBFS` residual across variable block sizes) while keeping Phase 1's `phase1_reference.bin` green, and verify 100% of `ctest` suites and `openspec validate --strict` pass across `default`, `radsan`, `asan-ubsan`, and `tsan` builds.
