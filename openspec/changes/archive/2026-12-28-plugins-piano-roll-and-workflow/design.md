# Design

## Context

Phase 1 (`foundation-engine-and-rack`, archived) established our C++20 + JUCE 8 foundation: a zero-allocation 3-thread `AudioEngine` verified under Clang 22 `RADSan`, `ASan+UBSan`, and `TSan`; a 960 PPQN integer-sample `TransportClock`; `SamplerVoicePool`; Kahn + longest-path PDC `MixerDag`; `ProjectState` (`livePlans_`/`liveSamples_` + `TrashQ`); pure C++ `ModalInputRouter`/`CommandParser`; docked dark JUCE UI; and `HeadlessSessionRunner` with a `< -120 dBFS` golden regression fixture. See [proposal.md](proposal.md) for Phase 2 motivation and scope.

Phase 2 introduces third-party plugins (`CLAP` + `VST3`/`LV2`), a 960 PPQN Piano Roll with FL-style Slide notes, `/` fuzzy search, a docked Sample/Plugin Browser, Undo/Redo, and JSON Save/Load—while preserving **three non-negotiable Phase 1 invariants**:
1. **Zero allocations, frees, locks, or disk/IPC calls on `AudioEngine::processBlock()`** (all plugin loading, scanning, state serialization, Piano Roll compilation, and `MixerDag` PDC recomputation stay off the RT thread).
2. **100% deterministic headless unit & system testability** (every Phase 2 subsystem must be fully testable in `leeos_tests` without external `.clap`/`.vst3` binaries installed on the host or an interactive desktop).
3. **Zero regressions on Phase 1** (existing `37/37` tests and `tests/golden/phase1_reference.bin` `< -120 dBFS` null-cancellation remain green).

## Goals / Non-Goals

**Goals:**
- Host **CLAP** natively (via official header-only C SDK `clap` `1.2.2`) and **VST3/LV2** (via `juce::AudioPluginFormatManager`) behind a single `IPluginNode` interface usable on both Channel Rack instruments and Mixer Insert FX slots (`kMaxFxSlotsPerInsert = 8`).
- Isolate third-party binary discovery inside a standalone **`leeos_plugin_scanner`** subprocess with persistent JSON cache + crash-quarantine blacklist.
- Support full 960 PPQN `PianoRollClip` editing per channel (including FL-style Slide portamento) compiled into immutable RT-safe `CompiledNoteSchedule` snapshots swapped via `SpscQueue<AudioCommand>` + `TrashQ`.
- Add command-level **Undo/Redo** (`u` / `Ctrl-r`), versioned JSON **Save/Load** (`:w` / `:e`), a **`/` Fuzzy Palette**, and a docked **Sample & Plugin Browser**.

**Non-Goals:**
- Out-of-process *live audio DSP* sandboxing (Bitwig-style shared-memory RT IPC per plugin is deferred to V2; Phase 2 runs scanning out-of-process and live DSP in-process).
- Multi-clip Playlist arrangement timeline, real-time STFT audio `Stretch`, live armed audio recording, or offline WAV bounce (deferred to Phase 3).
- MPE per-note polyphonic expression UI beyond FL-style Slide notes and velocity lanes.

## Architecture Overview

```mermaid
flowchart TB
    subgraph UI["UI / Main Thread (src/ui + src/model)"]
        Panes["WorkspaceComponent<br/>ChannelRack | PianoRoll | Browser | Mixer<br/>+ FuzzyPaletteOverlay (/) + PluginEditorWindow (go)"]
        Router["ModalInputRouter + CommandParser<br/>+ UndoStack (u / Ctrl-r)"]
        State["ProjectState + ProjectSerializer (JSON)<br/>owns livePlans_, liveSamples_, livePlugins_, liveSchedules_"]
        Catalog["PluginCatalog + ScannerClient<br/>(spawns leeos_plugin_scanner subprocess)"]
    end

    subgraph Bridge["Lock-Free Cross-Thread Boundary (Trivially Copyable PODs)"]
        CmdQ(["SpscQueue&lt;AudioCommand&gt;<br/>SwapPlan | SwapNoteSchedule | SetPluginParam | ..."])
        MidiQ(["SpscQueue&lt;MidiNoteEvent&gt;"])
        TrashQ(["SpscQueue&lt;RetiredPtr&gt;<br/>Plan | SampleData | NoteSchedule | PluginNode"])
    end

    subgraph RT["Real-Time Audio Thread (AudioEngine::processBlock — RADSan)"]
        Clock["TransportClock (960 PPQN)"]
        Sched["CompiledNoteSchedule Evaluator<br/>(Step Grid OR PianoRoll NoteOn/Off/Slide)"]
        Gen["Channel Generator<br/>SamplerVoicePool OR Instrument IPluginNode"]
        Dag["CompiledAudioPlan (MixerDag + PDC)<br/>Insert FX IPluginNode Chains → PdcDelayLine → Master"]
    end

    Panes --> Router
    Router --> State
    Catalog -.->|"PluginDescriptor"| State
    State -->|"raw ptrs / param events"| CmdQ
    CmdQ --> RT
    MidiQ --> RT
    Clock --> Sched --> Gen --> Dag
    RT -->|"retire old raw ptrs"| TrashQ
    TrashQ -.->|"reapTrashQueue() free on UI"| State
```

## Decisions

### 1. Unified `IPluginNode` Interface & CLAP + VST3/LV2 Backends
- **Decision**: Define a pure C++20 `IPluginNode` interface in `src/engine/PluginNode.h`:
  - `processBlock(float* left, float* right, int numSamples, const PluginEventSlice& events) noexcept` (zero RT heap allocations; receives pre-sliced sample-accurate `NoteOn`, `NoteOff`, `PitchSlide`, and `ParamChange` events).
  - `prepare(double sampleRate, int maxBlockSize)`, `reset()`, `ownLatencySamples() const noexcept`, `isBypassed() const noexcept`, `setBypassed(bool) noexcept`.
  - Headless parameter inspection: `paramCount()`, `paramInfo(int index)` (`id`, `name`, `defaultNormalized`, `currentNormalized`, `formattedValue`), `setParamNormalized(uint32_t paramId, float value)` (lock-free atomic/queue update).
  - State persistence: `saveStateBytes() -> std::vector<uint8_t>` and `loadStateBytes(std::span<const uint8_t>) -> bool` (UI thread only).
  - Optional GUI factory: `hasEditor() const`, `createEditorHandle()` (UI thread only).
- **Backends**:
  1. **`ClapPluginNode`** (`src/engine/ClapPluginHost.h/.cpp`): Uses official header-only **CLAP `1.2.2`** (`FetchContent` pinned to `https://github.com/free-audio/clap.git`, `GIT_TAG 1.2.2`), loading `.clap` shared libraries (`dlopen` on Linux, `LoadLibrary` on Windows), implementing `clap_host_t` (`params`, `latency`, `state`, `audio-ports`, `note-ports`, `gui`, `thread-check`), translating `PluginEventSlice` into `clap_input_events_t` on stack/pre-allocated buffers (zero RT allocs).
  2. **`JucePluginNode`** (`src/engine/JucePluginHost.h/.cpp`): Wraps `juce::AudioPluginInstance` via `juce::AudioPluginFormatManager` (`juce_audio_processors` with `JUCE_PLUGINHOST_VST3=1`, `JUCE_PLUGINHOST_LV2=1` on Linux), translating `PluginEventSlice` into a pre-allocated `juce::MidiBuffer` and `juce::AudioBuffer<float>` (no RT heap allocation).
  3. **`TestPluginNode`** (`src/engine/TestPluginNode.h/.cpp`): Deterministic pure-C++20 in-process synthetic plugin implementing `IPluginNode` (supports both *Synth* mode—sine/saw voice with pitch slide & gain/cutoff params—and *Effect* mode—configurable `ownLatencySamples` delay line + gain/drive params + deterministic state serialization). Used across all unit, integration, soak, golden, and sanitizer tests without external binaries!
- **Ownership & RT Lifetime**: Just like `livePlans_` and `liveSamples_`, `ProjectState` owns all active `std::shared_ptr<IPluginNode>` instances inside `livePlugins_` and passes raw `IPluginNode*` pointers into `CompiledAudioPlan` / `AudioEngine`. A plugin is only unloaded/destroyed on the UI thread after `AudioEngine` swaps in a replacement plan and returns the retired `CompiledAudioPlan*` / `IPluginNode*` via `TrashQ`.
- **Alternatives considered**:
  - *JUCE-only hosting (no native CLAP)*: JUCE does not natively host CLAP; wrapping CLAP via a third-party adapter loses direct sub-buffer event and latency control.

### 2. Out-of-Process Plugin Scanner (`leeos_plugin_scanner`)
- **Decision**: Build a lightweight standalone executable `leeos_plugin_scanner` (`src/scanner/main.cpp`) that accepts `--probe <pluginPath>` (and `--format clap|vst3|lv2`), loads one plugin binary per probe invocation (with a configurable timeout, default 10s), queries descriptors (`id`, `name`, `vendor`, `format`, `isInstrument`, `numInputs`, `numOutputs`, `path`), and writes a single JSON object to stdout.
- `PluginCatalog` (`src/model/PluginCatalog.h/.cpp`) invokes `IPluginScannerProcess` (production `SubprocessPluginScanner` spawning `leeos_plugin_scanner`; injectable `MockPluginScanner` in tests), caches valid descriptors + file mtimes in `~/.config/LeeOsDAW/plugin_cache.json` (or injected path in tests), and records crashing/timed-out binaries in `plugin_blacklist.json` so subsequent scans skip them automatically.
- **Rationale**: Third-party plugins routinely segfault or abort during initial probing; isolating one binary per subprocess guarantees the DAW never crashes during scanning.

### 3. 960 PPQN Piano Roll Data Model, Immutable RT Schedule & FL-Style Slide Math
- **Decision**:
  - `PianoRollNote` (`src/model/PianoRoll.h`): `uint32_t id`, `int64_t startTick` (`>= 0`), `int64_t durationTicks` (`>= 1`, default `240` = 1/16th), `int midiNote` (`0..127`), `float velocity` (`0.0f..1.0f`), `bool isSlide = false`.
  - Whenever Piano Roll notes change on the UI thread, `ProjectState` compiles a sorted, flat, immutable `CompiledNoteSchedule` (`struct ScheduledNoteEvent { int64_t tick; int channelIndex; int midiNote; float velocity; ScheduledEventKind kind; int64_t slideDurationTicks; };` where `kind` is `NoteOn`, `NoteOff`, or `SlideTarget`), stores it in `liveSchedules_`, and sends its raw pointer via `AudioCommandType::SwapNoteSchedule` (retiring old schedules via `TrashQ`).
  - Inside `AudioEngine::processBlock()`, if a channel has Piano Roll events in `CompiledNoteSchedule`, `TransportClock` tick interval `[startTick, endTick)` evaluates all crossing `ScheduledNoteEvent`s at exact sample offsets `[0, numSamples)` (replacing step-bitmask evaluation for that channel, while channels with empty Piano Rolls continue using their 16-step bitmask seamlessly).
  - **FL-Style Slide Portamento**: When a `SlideTarget(targetMidiNote, slideDurationTicks)` fires on a channel, every currently playing non-choking `SamplerVoice` on that channel records `slideStartSemitones`, `slideTargetSemitones = targetMidiNote`, `slideTotalSamples = std::max(1, round(slideDurationTicks / ticksPerSample))`, and linearly interpolates pitch in semitones per sample (smooth exponential frequency glide `exp2(currentSemitones / 12.0)` without retriggering attack!). For hosted CLAP/VST3 instruments, Slide emits pitch-bend / CLAP note-expression pitch events over the slide duration.
- **Alternatives considered**:
  - *Mutating `std::vector<PianoRollNote>` behind a mutex*: Violates RADSan and risks audio-thread priority inversion.

### 4. Undo/Redo History, JSON Project Persistence & `/` Fuzzy Palette
- **Decision**:
  - **Undo/Redo (`UndoStack` in `src/model/UndoStack.h/.cpp`)**: Before `ProjectState::applyCommand()` applies any undoable structural/editing command (step toggles, Piano Roll edits, channel/mixer edits, routing, plugin add/remove/bypass/param), capture a lightweight `ProjectSnapshot` (bounded ring of e.g. `128` entries; excludes transport play/stop, cursor moves, and quit). `u` in Normal mode restores previous snapshot and pushes current onto redo stack; `Ctrl-r` reapplies redo stack, pushing updated `CompiledAudioPlan*` / `CompiledNoteSchedule*` / step masks / atomics to `AudioEngine`.
  - **JSON Persistence (`ProjectSerializer` in `src/model/ProjectSerializer.h/.cpp`)**: Uses `juce::JSON` (already linked in `juce_core` — zero extra JSON dependency!) to read/write versioned `.leeos` JSON files (`"schemaVersion": 1`), storing `bpm`, `patternLength`, `channels[]` (name, `samplePath`, `stepMask`, `notes[]`, gain/pan/mute/solo/cutSelf, `targetInsert`, optional `instrumentPlugin` with base64-encoded state blob), `mixerNodes[]` (gain/pan/mute/solo + ordered `fxSlots[]` with descriptor + bypass + base64 state blob), and `mixerEdges[]`. Missing sample/plugin paths on load degrade gracefully with a statusline warning without losing other project data.
  - **Fuzzy Search (`FuzzyMatcher` + `FuzzyPaletteModel` in `src/model/FuzzyPalette.h/.cpp`)**: Pure C++20 subsequence scorer (favoring consecutive matches, word-boundary prefixes, and shorter strings) indexing four unified entry categories: `Action`, `Plugin`, `Parameter` (all parameters of plugins on focused channel/insert), and `Sample` (from indexed browser roots).

### 5. Canonical Phase 2 Keymap & Ex-Commands (Zero Collisions with Phase 1)
- **Global / Normal Additions**:
  - `/` (from `Normal`) -> `InputMode::FuzzyPalette` (type query, `Ctrl-n`/`Ctrl-p` or `Down`/`Up` selects match, `Enter` executes, `Esc` closes to `Normal`).
  - `u` -> Undo; `Ctrl-r` -> Redo.
  - `g` prefix in `Normal`: `gp` toggles/focuses **Piano Roll** pane for focused channel; `gb` toggles/focuses **Browser** pane; `go` opens pop-out native GUI for the focused channel instrument or selected mixer FX slot (with `Ctrl-Escape` or window close returning focus immediately to `WorkspaceComponent` in `Normal` mode).
  - `Ctrl-w h/j/k/l/w`: Cycles focus across all visible docked panes (`Browser`, `ChannelRack`, `PianoRoll`, `Mixer`).
- **Piano Roll (`FocusedPane::PianoRoll`)**:
  - `Normal`: `[count]h/l` moves time cursor by current grid snap (default `240` ticks = 1/16th); `[count]j/k` moves pitch cursor down/up by semitone; `Enter` inserts/deletes note at cursor; `i` enters `InsertStep` (rapid note draw + advance); `S` (`Shift+s`) toggles **Slide** flag on note at cursor; `<` / `>` shrinks/extends note duration by 1 grid snap; `-` / `=` nudges note velocity `±0.05`; `v` enters `Visual` block selection (`y` yank, `d`/`x` delete, `[count]p` paste, `K`/`J` transpose `+1`/`-1` semitone, `Ctrl-k`/`Ctrl-j` transpose `+12`/`-12` semitones, `Q` quantize selection to grid).
- **New Ex-Commands (`CommandParser`)**:
  - `:w [path]` / `:save [path]` — Save project JSON (reuses current project path if omitted).
  - `:e <path>` / `:open <path>` — Load project JSON.
  - `:scan [dir]` — Trigger out-of-process plugin scan (default standard Linux paths `/usr/lib/clap`, `~/.clap`, `/usr/lib/vst3`, `~/.vst3`, `/usr/lib/lv2`, `~/.lv2`, or custom dir).
  - `:plugin <ch> <query>` — Load matching instrument plugin onto 1-based channel `<ch>`.
  - `:fx <ins|master> <query>` — Append matching effect plugin onto mixer strip FX chain.
  - `:bypass <ins|master> <slot>` / `:rmfx <ins|master> <slot>` — Toggle bypass or remove 1-based FX slot.
  - `:param <target> <slot> <paramNameOrIdx> <0.0..1.0>` — Set normalized plugin parameter headlessly.
  - `:pr` — Toggle/focus Piano Roll; `:browser [dir]` — Toggle/focus Browser (optionally adding a sample directory).

### 6. Design-for-Testability Seams & 5-Tier Verification Architecture
- **Unit-Test Seams**:
  - `TestPluginNode` implements `IPluginNode` deterministically in memory (both Synth and Effect with configurable latency & parameters) — zero third-party `.clap`/`.vst3` binaries required to test instruments, FX chains, PDC recomputation, state save/load, and parameter automation.
  - `IPluginScannerProcess` lets unit/integration tests inject a `MockPluginScanner` simulating normal plugins, crashing plugins (non-zero exit / signal), and hung plugins (timeout) deterministically in milliseconds — alongside a real subprocess crash test using `leeos_plugin_scanner --self-test-crash`.
  - `PianoRoll`, `UndoStack`, `FuzzyMatcher`, `ProjectSerializer`, and Phase 2 `ModalInputRouter`/`CommandParser` rules are 100% pure headless C++20 with zero GUI dependencies.
- **System-Test Seam (`HeadlessSessionRunner` Phase 2 Extensions)**:
  - Extends `HeadlessSessionRunner` with `registerTestPlugin(...)`, `saveProject(path)`, `loadProject(path)`, `openFuzzyPalette(...)`, and Piano Roll note helpers so complete multi-minute sessions (hosted synth + 512-sample latency FX plugin + Piano Roll chords + 808 Slide notes + Undo/Redo + JSON save/reload) run faster-than-real-time under `RtAllocGuard` and `assertBufferFinite`.
- **5-Tier Verification Matrix**:
  - **Unit**: Piano Roll 960 PPQN sub-buffer NoteOn/NoteOff & FL-Slide pitch-glide math; `FuzzyMatcher` ranking; `UndoStack` invariants; `ProjectSerializer` round-trip & corrupt-file preservation; `PluginCatalog` crash blacklisting & cache hit; Phase 2 Vim keymap + 100k-keystroke fuzzing across all new panes/modes.
  - **Sanitizers**: Full CTest execution across `default`, `radsan` (Clang 22 `-fsanitize=realtime`), `asan-ubsan`, and `tsan` confirming zero RT allocations/locks, zero memory leaks on plugin/schedule retirement, and zero data races.
  - **Integration**: `TestPluginNode` (instrument + 512-sample latency FX) inside `AudioEngine` + `MixerDag` PDC impulse alignment; save -> reload -> bit-exact audio null test (`< -120 dBFS`); live plugin swap/bypass under `RtAllocGuard` + `TrashQ` reclamation; real `leeos_plugin_scanner` subprocess crash-quarantine integration test.
  - **System**: Extended `HeadlessSessionRunner` 2-minute soak test (Piano Roll + Slide + synth/FX `TestPluginNode`s + Undo/Redo + `/` palette + dynamic block sizes) + offscreen `WorkspaceComponent` smoke test covering `PianoRollPane`, `BrowserPane`, `FuzzyPaletteOverlay`, and mouse-to-Vim Piano Roll parity.
  - **Regression**: Both Phase 1's frozen `tests/golden/phase1_reference.bin` AND a new Phase 2 frozen golden reference `tests/golden/phase2_reference.bin` (Piano Roll + Slide + Synth + Latency FX PDC) must null out (`max(|actual - golden|) < 1e-6f`, `< -120 dBFS`) across variable block sizes.

## Risks / Trade-offs

- **[Risk] Third-party plugin GUIs on Linux X11 intercepting `Escape` or failing to embed cleanly** → Mitigation: Host plugin editors in a managed `PluginEditorWindow` (`juce::DocumentWindow`) with a top-level JUCE key listener + window-close focus restoration back to `WorkspaceComponent` in `Normal` mode, and always expose every parameter headlessly via `/` palette and `:param` so no workflow requires the native GUI.
- **[Risk] CLAP/VST3/LV2 plugin binaries misbehaving (allocating or locking) inside their own `process()` callback under RADSan** → Mitigation: Keep `TestPluginNode` 100% `[[clang::nonblocking]]`-clean so our entire host engine, event slicing, and mixer DAG remain strictly verified under Clang 22 RADSan; external third-party binaries are only loaded at user runtime, never in RADSan unit tests.
- **[Risk] `juce_audio_processors` increasing compile times** → Mitigation: Isolate `ClapPluginHost` + `JucePluginHost` into a dedicated `leeos_plugins` static library linked by `leeos_daw` and `leeos_tests`, keeping `leeos_engine` lean and fast to rebuild.
- **[Risk] Real-time safety when undoing/redoing structural changes or loading projects** → Mitigation: `UndoStack` and `ProjectSerializer` run exclusively on the UI thread, mutating `ProjectState` and pushing replacement immutable `CompiledAudioPlan*` / `CompiledNoteSchedule*` pointers over `SpscQueue<AudioCommand>`, retiring old objects through `TrashQ`.
