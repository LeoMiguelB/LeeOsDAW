# LeeOsDAW Golden Patterns Map

Curated canonical exemplars for each subsystem. When planning or implementing a change (especially on low-thinking models), copy the structure, seams, and testing style of the matching exemplar rather than inventing a new convention.

## 1. Pure Model / State Machine (Hardware-Independent)

Keep logic, state transitions, and validation out of JUCE UI components and OS callbacks.

- **Exemplars:**
  - `src/model/HelpModel.h` / `src/model/HelpModel.cpp`
  - `src/model/FuzzyPalette.h` / `src/model/FuzzyPalette.cpp`
  - `src/model/SamplePickerModel.h` / `src/model/SamplePickerModel.cpp`
  - `src/model/QwertyPiano.h`
- **Unit test exemplars:**
  - `tests/test_help_model.cpp`
  - `tests/test_fuzzy_palette.cpp`
  - `tests/test_sample_picker.cpp`

## 2. Modal Keybindings & Ex-Commands

All keyboard navigation, mode transitions, and `:command` parsing route through pure model types before touching UI or engine state.

- **Exemplars:**
  - `src/model/ModalInputRouter.h` / `src/model/ModalInputRouter.cpp`
  - `src/model/CommandParser.h` / `src/model/CommandParser.cpp`
  - `src/model/ProjectCommand.h`
- **Unit test exemplars:**
  - `tests/test_vim_router.cpp`

## 3. Real-Time Audio Engine, DSP & Lock-Free Messaging

Real-time audio callbacks must perform **zero heap allocations and zero locks**. Always audit **every** early-return path in `AudioEngine::processBlock` (such as `activePlan == nullptr`) so smoothers, meters, and state updates still advance when transport is idle or no plan is active.

- **Exemplars:**
  - `src/engine/AudioEngine.h` / `src/engine/AudioEngine.cpp`
  - `src/engine/OnePoleSmoother.h`
  - `src/engine/SpscQueue.h`
  - `src/engine/Metronome.h`
  - `src/engine/MixerDag.h` / `src/engine/MixerDag.cpp`
- **Unit / integration test exemplars:**
  - `tests/test_clock_and_sampler.cpp`
  - `tests/test_mixer_dag.cpp`
  - `tests/test_mixer_sends_and_sidechain.cpp`

## 4. Plugin Hosting, Sandboxing & Offline Export

Keep plugin host calls behind `PluginNode` / `IPluginHostTransport` seams; verify offline bounce mode (`setNonRealtime`) ordering relative to state restoration.

- **Exemplars:**
  - `src/engine/PluginNode.h` / `src/engine/TestPluginNode.h`
  - `src/engine/JucePluginHost.h` / `src/engine/JucePluginHost.cpp`
  - `src/engine/ClapPluginHost.h` / `src/engine/ClapPluginHost.cpp`
  - `src/engine/OfflineExporter.h` / `src/engine/OfflineExporter.cpp`
  - `src/engine/OutOfProcessPluginNode.h` / `src/engine/OutOfProcessPluginNode.cpp`
- **Test exemplars:**
  - `tests/test_plugin_hosting.cpp`
  - `tests/test_plugin_sandbox.cpp`
  - `tests/test_recording_and_export.cpp`

## 5. Project State, Undo & Serialization

- **Exemplars:**
  - `src/model/ProjectState.h` / `src/model/ProjectState.cpp`
  - `src/model/ProjectSerializer.h` / `src/model/ProjectSerializer.cpp`
  - `src/model/UndoStack.h` / `src/model/UndoStack.cpp`
- **Test exemplars:**
  - `tests/test_engine_and_state.cpp`

## 6. UI Panes, Overlays & Theme

UI components render from pure model state and forward user gestures back to model/command seams. Keep colours and typography in `Theme.h`. For new UI views or overlays, present a layout wireframe for user approval before coding if the ticket requests one or if layout is unspecified.

- **Exemplars:**
  - `src/ui/ExportProgressOverlay.h` / `src/ui/ExportProgressOverlay.cpp`
  - `src/ui/HelpOverlay.h` / `src/ui/HelpOverlay.cpp`
  - `src/ui/FuzzyPaletteOverlay.h` / `src/ui/FuzzyPaletteOverlay.cpp`
  - `src/ui/WorkspaceComponent.h` / `src/ui/WorkspaceComponent.cpp`
  - `src/ui/Theme.h`
- **Test exemplars:**
  - `tests/test_ui_smoke.cpp`

## 7. Headless System, Soak & Golden Regression Tests

- **Exemplars:**
  - `tests/HeadlessSessionRunner.h` / `tests/HeadlessSessionRunner.cpp` (includes `verifyCountInDownbeatAlignment`)
  - `tests/TestHelpers.h` / `tests/TestHelpers.cpp` (includes `AudioSanityReport`, `analyzeBuffer`, `assertAudioSanity`, `findFirstAudibleSample`, `assertOnsetWithinBlocks`)
  - `tests/test_system_soak.cpp`
  - `tests/test_golden_regression.cpp`
  - `tests/test_usability_invariants.cpp` (live MIDI onset, downbeat count-in alignment, `activePlan == nullptr` idle rendering, strict `TestPluginNode` contract ordering)

## 8. User-Facing Documentation (All 5 Targets)

Whenever user-facing behaviour, keybindings, Ex-commands, or workflows change, check every one of these five locations:

1. `docs/wiki/` (deep-reference wiki page for the affected subsystem)
2. `docs/index.md`
3. `docs/keywords.md`
4. `docs/workflows/` (matching task-based workflow guide)
5. `README.md` (feature/link summary)
