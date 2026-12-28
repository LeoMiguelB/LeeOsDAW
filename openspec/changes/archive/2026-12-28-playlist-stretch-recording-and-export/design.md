# Design

## Context

Phases 1 and 2 (both archived in `openspec/changes/archive/`) established our C++20 + JUCE 8.0.18-security + CLAP 1.2.2 architecture with `63/63` tests passing across `default`, `radsan`, `asan-ubsan`, and `tsan`, including frozen `< -120 dBFS` golden audio regression fixtures for both Phase 1 (`phase1_reference.bin`) and Phase 2 (`phase2_reference.bin`). See [proposal.md](proposal.md) for Phase 3 motivation and scope.

Phase 3 completes the production workflow—multi-pattern Song Playlist, real-time 0 ms RAM-read-ahead STFT `Stretch`, parallel pre/post Mixer sends & sidechain, live armed recording via SPSC ring buffer, and offline 32-bit float / 16-bit TPDF-dithered WAV bounce—while preserving every Phase 1 & Phase 2 invariant:
1. **Zero real-time heap allocations, frees, locks, or disk I/O inside `AudioEngine::processBlock()`** (verified under Clang 22 `RADSan` and `RtAllocGuard`).
2. **100% deterministic headless unit & system testability** (no audio hardware, microphone, or display server required in `leeos_tests`).
3. **Zero regressions** on Phase 1 (`phase1_reference.bin`) and Phase 2 (`phase2_reference.bin`) golden fixtures.

## Goals / Non-Goals

**Goals:**
- Support multiple patterns (`PatternBank`) and a 960 PPQN `PlaylistModel` holding Pattern clips, Audio clips (with optional `Stretch`), and Automation clips compiled into an immutable `CompiledPlaylistPlan` swapped lock-free into `AudioEngine`.
- Implement a self-contained, pre-allocated real-time `StftStretcher` (radix-2 FFT + Hann analysis/synthesis window + phase-vocoder instantaneous-frequency phase accumulation) reading ahead in RAM by `fftSize` samples for 0 ms effective clip latency.
- Extend `MixerEdgeSpec` / `CompiledEdge` to support weighted parallel pre-fader sends, post-fader sends, and zero-bleed auxiliary sidechain inputs (`PluginSidechainSlice`) with full longest-path PDC alignment.
- Implement `AudioRecorder` (pre-allocated stereo float SPSC ring buffer + injectable background `IWavDiskWriter` thread) wired into `DeviceController` audio input capture.
- Implement `OfflineExporter` (32-bit IEEE float WAV + 16-bit PCM WAV with deterministic PRNG TPDF dithering + PDC tail flush).

**Non-Goals:**
- Disk-streaming playback for multi-gigabyte stems (all Audio clips remain in-RAM `SampleData` buffers in V1).
- Out-of-process live plugin DSP sandboxing (deferred to V2).
- MP3/FLAC/OGG compressed export encoders or MIDI file import/export (WAV 32f + 16b TPDF cover V1 bounce needs cleanly).

## Architecture Overview

```mermaid
flowchart TB
    subgraph UI["UI / Main Thread (src/ui + src/model)"]
        Panes["WorkspaceComponent<br/>Browser | ChannelRack | PianoRoll | Playlist (ga) | Mixer"]
        State["ProjectState + UndoStack + ProjectSerializer (v2/v1)<br/>PatternBank + PlaylistModel + MixerSends"]
        Export["OfflineExporter<br/>(32f WAV / 16b TPDF WAV)"]
    end

    subgraph BG["Background Disk Threads"]
        Loader["SampleLoader ThreadPool"]
        RecWriter["AudioRecorder Disk Writer<br/>(drains RecRingQ -> .wav)"]
    end

    subgraph Bridge["Lock-Free Cross-Thread Boundary (Trivially Copyable PODs)"]
        CmdQ(["SpscQueue&lt;AudioCommand&gt;<br/>SwapPlan | SwapNoteSchedule | SwapPlaylistPlan | TransportMode"])
        RecQ(["SpscQueue&lt;StereoFrame&gt;<br/>Pre-allocated Recording Ring Buffer"])
        TrashQ(["SpscQueue&lt;RetiredPtr&gt;<br/>Plan | Sample | NoteSchedule | PlaylistPlan | Plugin"])
    end

    subgraph RT["Real-Time Audio Thread (AudioEngine::processBlock — RADSan)"]
        Clock["TransportClock (960 PPQN)<br/>Pattern Mode OR Song Mode"]
        PL["CompiledPlaylistPlan Evaluator<br/>Pattern Clips + Audio Clips (StftStretcher) + Automation"]
        Gen["Channel Generators<br/>SamplerVoicePool / Instrument IPluginNode"]
        Dag["CompiledAudioPlan (MixerDag + PDC)<br/>Pre/Post Parallel Sends + Sidechain + FX Chains"]
        Cap["Armed Input Tap -> RecQ"]
    end

    Panes --> State
    State --> CmdQ --> RT
    State --> Export
    Loader -.-> State
    Cap --> RecQ --> RecWriter
    RecWriter -.->|"auto-import take WAV"| State
    Clock --> PL --> Gen --> Dag
    RT --> TrashQ -.->|"reapTrashQueue()"| State
```

## Decisions

### 1. Multi-Pattern Bank & Immutable `CompiledPlaylistPlan`
- **Decision**:
  - `PatternData` (`src/model/Playlist.h`): stores `std::string name`, `int lengthSteps`, per-channel `uint64_t stepMask`, and per-channel `PianoRollClip`. `ProjectState` keeps `patterns_` (`std::vector<PatternData>`, default 1 pattern so Phase 1/2 behavior is 100% preserved) and `activePatternIndex_`. Editing steps or Piano Roll notes edits `patterns_[activePatternIndex_]` and keeps `channels_[i].stepMask` / `channels_[i].pianoRoll` synchronized.
  - `PlaylistClip` (`src/model/Playlist.h`): `uint32_t id`, `PlaylistClipKind` (`Pattern`, `Audio`, `Automation`), `int trackIndex` (`0..kMaxPlaylistTracks-1`), `int64_t startTick`, `int64_t durationTicks`, `bool muted`, plus kind-specific payload:
    - `Pattern`: `int patternIndex`, `int64_t offsetTicks`.
    - `Audio`: `std::string samplePath`, `const SampleData* sample`, `int64_t sourceOffsetSamples`, `float gainDb`, `int targetInsert`, `bool stretchEnabled`, `float stretchRatio` (`0.25..4.0`), `float pitchSemitones` (`-24..+24`), `double originalBpm` (`0` = manual ratio, `>0` = BPM-locked).
    - `Automation`: `AutomationTarget` (mixer fader/pan or plugin param), `std::vector<AutomationPoint>` (`int64_t tickOffset`, `float value` in `0..1`, sorted).
  - On any Playlist or Pattern edit, `ProjectState` compiles an immutable `CompiledPlaylistPlan` (`std::unique_ptr<CompiledPlaylistPlan>` owned in `livePlaylistPlans_`) containing flattened song-space `ScheduledNoteEvent`s for all Pattern clips, sorted active `CompiledAudioClip` descriptors (with pre-allocated `StftStretcher` state per audio clip!), and `CompiledAutomationLane`s, then swaps its raw pointer into `AudioEngine` via `AudioCommandType::SwapPlaylistPlan` (retiring old plans via `TrashQ`).
- **Alternatives considered**:
  - *Evaluating nested `Pattern -> Clip -> Note` pointer graphs live on the RT thread*: Harder to keep cache-local and requires multiple pointer indirections; flattening into `CompiledPlaylistPlan` keeps `processBlock()` simple, fast, and strictly RADSan-clean.

### 2. Self-Contained Pre-Allocated Real-Time `StftStretcher` (0 ms RAM Read-Ahead)
- **Decision**: Implement `StftStretcher` (`src/engine/StftStretcher.h/.cpp`) as a pure C++20, zero-allocation phase-vocoder using an in-house radix-2 Cooley-Tukey FFT (`kFftSize = 1024`, `kHopSize = 256`, 4x overlap-add Hann window):
  - All buffers (`analysisWindow`, `fftReal`, `fftImag`, `prevAnalysisPhase`, `sumSynthesisPhase`, `overlapL/R`, `outputRingL/R`) are allocated once during `prepare()` on the UI thread (inside `CompiledPlaylistPlan` construction).
  - **0 ms Clip Latency via RAM Read-Ahead**: Because Audio clips live in RAM (`const SampleData*`), when an audio clip starts at `songTick == clip.startTick`, `StftStretcher` pre-primes its overlap-add synthesis buffer by reading `kFftSize` samples ahead from the in-RAM `SampleData` (zero-padding before frame 0) so the very first output sample at `clip.startTick` aligns phase-accurately with the timeline at 0 ms effective lag!
  - Independent pitch shifting is achieved by resampling the time-stretched synthesis output (linear/cubic interpolation at `exp2(pitchSemitones / 12.0)` while scaling the STFT time-stretch factor by the reciprocal), guaranteeing smooth, finite audio with zero external library dependencies and zero RT heap allocations.
- **Alternatives considered**:
  - *Pulling Rubber Band / Signalsmith via FetchContent*: Adds external build/license surface and potential hidden allocations under Clang 22 RADSan; a clean 250-line pre-allocated C++20 radix-2 phase vocoder is 100% deterministic, RADSan-verified, and ideal for creative spectral stretching.

### 3. Parallel Pre/Post Mixer Sends & Sidechain Auxiliary Routing
- **Decision**:
  - Extend `MixerEdgeSpec` (`src/engine/MixerDag.h`) with `float sendGainLinear = 1.0f`, `SendTapPoint tapPoint = SendTapPoint::PostFader` (`PreFader`, `PostFader`, `Sidechain`).
  - Default edges (`ins1..16 -> Master`) remain `PostFader, gain = 1.0f` — 100% backward-compatible with Phase 1 and Phase 2!
  - In `CompiledAudioPlan::execute()`:
    - Each node `u` has pre-allocated `preFaderL/R[u]` (captured right after FX chain, before strip fader/pan), `scratchL/R[u]` (post-fader/pan), and `sidechainL/R[u]` (summed from incoming `Sidechain` edges, passed to FX `IPluginNode::processBlockWithSidechain(...)` or `PluginEventSlice` sidechain pointers).
    - `MixerDag::compile()` computes longest-path PDC across **all** edges (`PreFader`, `PostFader`, `Sidechain`) so parallel dry, wet-send, and sidechain-key signals arrive at every downstream insert and Master in exact sample alignment.
    - `TestPluginNode` Effect mode gains a simple deterministic sidechain ducker (`sidechainDuckAmount` param or automatic gain reduction when `sidechainL/R` energy exceeds threshold) so sidechain routing is directly verifiable in headless audio tests!

### 4. Lock-Free Armed Recording (`AudioRecorder`) & Offline Bounce (`OfflineExporter`)
- **Decision**:
  - **`AudioRecorder`** (`src/engine/AudioRecorder.h/.cpp`):
    - Holds a pre-allocated `SpscQueue<StereoSampleFrame, 65536>` (~1.36 seconds of stereo float headroom @ 48 kHz) plus atomic `isRecording_`, `armedInsert_`, `overrunCount_`, and `framesCaptured_`.
    - `DeviceController` / `IAudioDeviceBackend` extends its audio callback to optionally pass `const float* inL, const float* inR` hardware input buffers into `AudioEngine::processBlockWithInput(...)` (keeping `processBlock(outL, outR, n)` as a zero-input wrapper so all existing callers remain untouched!).
    - A dedicated background `std::thread` (or injectable `ManualRecordingPump` in deterministic tests!) drains `RecRingQ` and writes a 32-bit float or 24-bit PCM WAV file via `juce::WavAudioFormat`. On stop, `ProjectState` polls completed recordings and auto-inserts a new `PlaylistClipKind::Audio` clip at the recording start tick.
  - **`OfflineExporter`** (`src/engine/OfflineExporter.h/.cpp`):
    - Pure headless function `OfflineExporter::exportWav(ProjectState&, AudioEngine&, const ExportOptions&)` running on a fresh deterministic render pass (or cloned headless `AudioEngine` + `ProjectState` snapshot so live playback isn't disturbed!).
    - Computes total song/pattern duration + `totalMasterLatencySamples` PDC flush tail, renders in fixed `512`-sample blocks, and writes:
      - `ExportFormat::Wav32Float`: 32-bit IEEE float stereo WAV (`juce::WavAudioFormat`, bit depth 32, floating point).
      - `ExportFormat::Wav16PcmTpdf`: 16-bit signed PCM stereo WAV with deterministic xorshift64* **TPDF dither** (`(u1 - u2) * (1.0f / 32768.0f)` where `u1, u2 ~ U[0, 1)`) before rounding & clamping to `[-32768, 32767]`.

### 5. Canonical Phase 3 Keymap, Ex-Commands & Schema v2 Migration
- **Keymap**:
  - `ga` (from `Normal`) -> toggles/focuses docked `PlaylistPane`.
  - `Ctrl-t` (from `Normal`) -> toggles `TransportMode::Pattern` ↔ `TransportMode::Song`.
  - `Ctrl-w h/j/k/l/w`: Cycles across all visible docked panes (`Browser`, `ChannelRack`, `PianoRoll`, `Playlist`, `Mixer`).
  - Inside `PlaylistPane` (`Normal`): `[count]h/l` moves bar cursor (`960 * 4` ticks or 1 beat snap); `[count]j/k` moves track cursor; `Enter` places/removes clip of active pattern at cursor; `x` deletes clip at cursor; `m` mutes clip at cursor; `S` slices clip at cursor; `<` / `>` trims clip duration; `v` Visual selection (`y` yank, `d`/`x` delete, `[count]p` paste).
- **New Ex-Commands**:
  - `:pat <1..64> [name]` — Select (or create) pattern `n`.
  - `:mode <pat|song>` — Switch transport mode.
  - `:playlist` — Toggle/focus Playlist pane.
  - `:clip pat <track> <bar> <patIdx> [bars]` / `:clip audio <track> <bar> <path> [insert]` — Place Pattern or Audio clip on Playlist.
  - `:auto <track> <bar> <bars> <target> <startVal> <endVal>` — Add piecewise-linear Automation clip.
  - `:stretch <clipId> <on|off> [ratio] [semitones] [origBpm]` — Configure real-time STFT Stretch on an Audio clip.
  - `:send <insU> <insV|master> <gainDb> [pre|post]` — Add/update weighted parallel send.
  - `:sidechain <insU> <insV>` — Add zero-bleed auxiliary sidechain route.
  - `:arm <insN|off>` — Arm mixer insert for live input recording.
  - `:rec [path]` — Start/stop armed audio recording.
  - `:export <path> [32f|16b]` — Offline WAV bounce.
- **Schema v2 Migration**: `ProjectSerializer` writes `"schemaVersion": 2` and accepts both `1` and `2` on load (migrating `v1` single-pattern state into Pattern 1 and `v1` edges into `PostFader, gain = 1.0f`).

### 6. Design-for-Testability Seams & 5-Tier Verification Matrix
- **Unit-Test Seams**:
  - `StftStretcher`: Tested standalone on pure sine waves (verifying pitch invariance under `1.5x` stretch, pitch shift frequency accuracy under `+7` semitones, 0 ms transient onset alignment, finite samples, and 0 RT allocations under `RtAllocGuard`).
  - `PlaylistModel` & `CompiledPlaylistPlan`: Pure C++20 unit tests for multi-pattern switching, Pattern/Audio/Automation clip compilation, slicing, Visual yank/paste, and automation breakpoint interpolation.
  - `MixerDag` Parallel Sends & Sidechain: Unit tests for pre-fader vs. post-fader gain independence, multi-path PDC alignment (dry 0-sample + wet 512-sample send + sidechain), cycle rejection on sends/sidechain, and `TestPluginNode` sidechain ducking.
  - `AudioRecorder`: Injectable deterministic `MockAudioDeviceBackend` input stream + `ManualRecordingPump` verifying wait-free capture, zero RT allocs, WAV file integrity, overrun counter, and auto-import into Playlist.
  - `OfflineExporter`: Unit tests verifying valid WAV headers (32-bit IEEE float & 16-bit PCM), `< -120 dBFS` null match between 32f bounce and live `HeadlessSessionRunner` render, and TPDF dither noise floor / zero-DC properties on 16-bit export.
- **System-Test Seam (`HeadlessSessionRunner` Phase 3 Extensions)**:
  - Adds Song-mode arrangement helpers, synthetic audio input injection for recording, and offline export verification so full 2-minute Phase 3 Song sessions run faster than real time under `RtAllocGuard` and `assertBufferFinite`.
- **5-Tier Verification Matrix**:
  - **Unit**: All 5 new Phase 3 unit test suites + Phase 3 `CommandParser`/`ModalInputRouter` 100k fuzzing across all 5 panes.
  - **Sanitizers**: Full `ctest` across `default`, `radsan`, `asan-ubsan`, and `tsan`.
  - **Integration**: Live Song playback combining Pattern clips + STFT-stretched Audio clips + Automation sweeps + Parallel 512-sample Send PDC + Sidechain ducking + Armed recording + Save/Reload (`v2` and `v1` migration) + Offline 32f/16b bounce.
  - **System**: 2-minute accelerated Phase 3 Song soak test (`tests/test_phase3_soak.cpp`) + offscreen `PlaylistPane` UI smoke test (`tests/test_ui_smoke.cpp`).
  - **Regression**: Phase 1 (`phase1_reference.bin`), Phase 2 (`phase2_reference.bin`), AND new Phase 3 (`phase3_reference.bin` — Song mode + STFT Stretch + Automation + Parallel Send PDC) all null out `< 1e-6f` (`< -120 dBFS`) across variable block sizes.

## Risks / Trade-offs

- **[Risk] STFT phase vocoder CPU cost under unoptimized sanitizer builds (`tsan`/`asan`)** → Mitigation: Keep `kFftSize = 1024`, `kHopSize = 256` with an in-place iterative radix-2 FFT and precomputed twiddle tables so each stretched clip uses minimal CPU and runs comfortably in real time even under sanitizers.
- **[Risk] Background recording writer thread races with stop/teardown under TSan** → Mitigation: Use `std::atomic<bool>` stop flags with `std::memory_order_release`/`acquire` and join the writer thread cleanly on `stopRecording()` and destructor; never touch `ProjectState` directly from the writer thread (hand off completed WAV path via a mutex-guarded or atomic completion queue polled on the UI thread).
- **[Risk] Breaking Phase 1 or Phase 2 golden fixtures when extending `AudioEngine` / `MixerDag`** → Mitigation: Keep `TransportMode::Pattern` as the default mode, keep `CompiledAudioPlan` fast-path identical when no pre-fader/sidechain sends are present, and run Phase 1 & Phase 2 golden null-tests on every wave.
