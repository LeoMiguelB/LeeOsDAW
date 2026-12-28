# Proposal

## Why

Phase 1 (`foundation-engine-and-rack`) delivered a rock-solid, RADSan/TSan/ASan-verified beat-making core with a 16-step Channel Rack, in-RAM sampler voices, a PDC-capable Mixer DAG, and a docked modal Vim workspace. However, to write full musical ideas—not just drum loops—producers need melodic note editing (a 960 PPQN Piano Roll with FL-style Slide notes), third-party synth and effect plugins (CLAP first-class plus VST3/LV2), instant `/` fuzzy search for plugins/parameters/samples, an in-app sample/plugin browser, undo/redo, and project save/load. Phase 2 (`plugins-piano-roll-and-workflow`) adds these studio-essential capabilities directly on top of Phase 1's lock-free engine and `ProjectCommand` architecture without breaking real-time safety or keyboard/mouse parity.

## What Changes

- **Unified Plugin Hosting (`CLAP` + `VST3`/`LV2`)**:
  - Introduce a unified `PluginNode` abstraction hosting **CLAP** plugins natively via the official C SDK alongside **VST3** and **LV2** plugins via JUCE's plugin host layer, usable both as Channel Rack instrument generators and as ordered FX slots on Mixer Inserts (`1..16` + Master).
  - Run plugin discovery in an **out-of-process scanner helper executable** (`leeos_plugin_scanner`) with persistent scan cache and crash-quarantine blacklisting so broken third-party binaries can never crash the DAW on startup.
  - Expose every plugin parameter headlessly for modal `h`/`l` tweaking and `/` fuzzy search, wire plugin-reported latency directly into `MixerDag`'s longest-path PDC compiler, and support `[go]` pop-out native plugin GUI windows (X11/Win32) with guaranteed focus-escape back to the DAW.
- **960 PPQN Piano Roll & FL-Style Slide Notes**:
  - Add a docked Piano Roll pane editing full 960 PPQN note events (pitch, start tick, duration, velocity, and FL-style Slide/portamento notes) per channel, with Vim motions, Visual Block selection (`y`/`d`/`p`, transpose, velocity nudge, quantize), and full mouse draw/resize/drag parity.
  - Feed sample-accurate `NoteOn`/`NoteOff`/pitch-slide events from the Piano Roll directly into both `SamplerVoicePool` and hosted instrument `PluginNode`s.
- **Workflow Essentials (`/`, Browser, Undo/Redo, Save/Load)**:
  - Add a `/` **Fuzzy Command, Plugin, Parameter & Sample Palette** overlay so users can search and invoke actions, load plugins/samples, or tweak any plugin parameter without leaving the keyboard.
  - Add a docked **Sample & Plugin Browser** pane with live preview and one-key/click loading into the focused channel or insert.
  - Add multi-level **Undo / Redo** (`u` / `Ctrl-r`) over `ProjectCommand` mutations and deterministic JSON **Project Save / Load** (`:w [path]`, `:e <path>`) preserving channels, step grids, Piano Roll notes, mixer DAG routing/controls, and plugin state blobs.
- **Testing & Documentation**:
  - Build a deterministic in-process mock/synthetic `TestPluginNode` (configurable latency, parameters, and synth/effect DSP) and injectable scanner runner so every Phase 2 feature runs headlessly under `HeadlessSessionRunner`, golden-render null tests, `RADSan`, `ASan+UBSan`, and `TSan` without requiring third-party plugins installed on CI.
  - Update `docs/wiki/` and `README.md` with Mermaid diagrams and beginner guides covering the Piano Roll, Plugin Hosting, Fuzzy Palette, Browser, Undo/Redo, and Save/Load.

## Capabilities

### New Capabilities
- `plugin-hosting`: Unified CLAP/VST3/LV2 `PluginNode` hosting for instruments and mixer insert FX chains, out-of-process plugin scanning with crash blacklisting, headless parameter control, PDC latency integration, and `[go]` pop-out plugin GUIs with focus escape.
- `piano-roll`: 960 PPQN melodic note sequencing and editing per channel with variable durations, velocities, FL-style Slide notes, modal Vim motions/Visual Block operators, and mouse click/drag parity.
- `project-persistence`: Non-destructive JSON project save/load (`:w` / `:e`), multi-level command undo/redo (`u` / `Ctrl-r`), `/` fuzzy command/plugin/parameter/sample palette, and docked Sample & Plugin Browser.

### Modified Capabilities
- `channel-rack`: Extend channels to host either an in-RAM one-shot sampler or an instrument `PluginNode` and play either step-grid triggers or 960 PPQN Piano Roll note clips.
- `mixer-dag`: Extend mixer insert strips and Master Bus to host ordered FX `PluginNode` chains whose live-reported latencies drive automatic longest-path PDC recomputation.
- `vim-workspace`: Extend docked pane navigation, modal bindings, and statusline to include the Piano Roll pane, Sample/Plugin Browser pane, `/` fuzzy palette overlay, `[go]` plugin GUI focus-escape, and `u`/`Ctrl-r` undo/redo.

## Impact

- **Build & Toolchain**: Adds `clap` C headers (`FetchContent` pinned), `juce_audio_processors` module (with `JUCE_PLUGINHOST_VST3=1`, `JUCE_PLUGINHOST_LV2=1` on Linux), and a new `leeos_plugin_scanner` helper executable target in `CMakeLists.txt`.
- **Engine & Model**: Extends `CompiledAudioPlan`, `AudioEngine`, `ProjectState`, `ModalInputRouter`, `CommandParser`, and `HeadlessSessionRunner` while preserving Phase 1's strict zero-allocation RT callback invariants and `< -120 dBFS` Phase 1 golden regression baseline.
- **UI & Docs**: Adds `PianoRollPane`, `BrowserPane`, `FuzzyPaletteOverlay`, and `PluginEditorWindow` under `src/ui/`, and updates `docs/wiki/` (`Home.md`, `Modes-and-Keybindings.md`, `Ex-Commands-Reference.md`, `Mixer-and-Signal-Flow.md`, plus new Piano Roll & Plugin Hosting wiki pages).
