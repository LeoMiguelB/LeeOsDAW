# Design

## Context

See [proposal.md](proposal.md) for motivation. At `HEAD` (`8ff4288`):

- `StftStretcher` (`src/engine/StftStretcher.h/.cpp`) implements a fixed 1024-point Hann phase vocoder with 256-sample hops and per-channel independent phase unwrapping. It is owned per stretched `CompiledAudioClipRuntime` (`std::unique_ptr<StftStretcher>`), allocated off-thread in `compilePlaylistPlan`, and driven on the real-time audio thread in `AudioEngine::processBlock` via `primeFromSample(...)` and `renderAdd(...)`.
- `PlaylistClip` (`src/model/Playlist.h`) stores `gainDb`, `targetInsert`, `muted`, `stretchEnabled`, `stretchRatio`, `pitchSemitones`, and `originalBpm`, but has no `pan` field and no linkage to `ChannelModel`.
- `ProjectState` (`src/model/ProjectState.h/.cpp`) already exposes `ProjectState(AudioEngine&, SampleLoader&, bool createDefaultChannels = true)`, which `src/main.cpp` invokes with the default `true`. Several UI/model paths assume `channels_.size() >= 1` (e.g., `deleteChannel` guards `channels_.size() <= 1`, `ChannelRackPane::paint` renders blank space when `channels_.empty()`, and `PianoRollPane` / `WorkspaceComponent` clamp cursor indices).

## Goals / Non-Goals

**Goals:**
- Upgrade `StftStretcher` internals to Signalsmith Stretch (`signalsmith-stretch`, MIT) with `presetDefault(2, sampleRate)`, multi-band phase-locking, stereo coherence, crisp transient preservation, 0 ms read-ahead clip alignment, multi-loop wrap continuity, and **0 heap allocations** in `primeFromSample` / `renderAdd` / `reset`.
- Introduce FL-style synced `[AUDIO]` Channel Rack rows (`ChannelKind::AudioClip`) linked 1-per-unique-audio-source-path to Playlist Audio clips, with bidirectional sync for insert routing, gain, stereo pan, mute, and solo, plus undoable linked-clip deletion.
- Launch desktop `leeos_daw` (`src/main.cpp`) with `createDefaultChannels = false` (empty Channel Rack) while keeping headless tests (`createDefaultChannels = true`) 100% intact, and harden every `channels_.empty()` path across engine, model, router, and UI.

**Non-Goals:**
- Implementing multiple selectable stretch algorithms (e.g., granular/elastique UI dropdown) beyond Signalsmith Stretch `presetDefault`.
- Reworking the Sampler voice pool (`SamplerVoicePool`) to use time-stretching (this change upgrades Playlist `Stretch`-mode Audio clips only).
- Changing `.leeos` schema version away from `schemaVersion: 2` (all new JSON fields are additive and backward-compatible).

## Architecture Overview

```mermaid
flowchart TD
    subgraph OffThread["Off-Thread / Message Thread"]
        PS["ProjectState\n(ChannelModel + PlaylistModel)"]
        CMP["compilePlaylistPlan()\npre-allocates StftStretcher\nat engine sampleRate"]
        SER["ProjectSerializer\n(.leeos v2 JSON + UndoStack)"]
        PS --> CMP
        PS <--> SER
    end

    subgraph Sync["Bidirectional FL [AUDIO] Sync"]
        CR["ChannelModel\nkind=AudioClip\nlinkedAudioSamplePath"]
        PL["PlaylistClip (Audio)\nsamplePath, targetInsert,\ngainDb, pan, muted"]
        CR <-->|"insert, gain, pan, mute, solo\n(undoable)"| PL
    end

    PS --- Sync

    subgraph RT["Real-Time Audio Thread (0 Heap Allocs)"]
        AE["AudioEngine::processBlock"]
        SS["StftStretcher\n(SignalsmithStretch<float>\npresetDefault(2, sr)\n+ fixed scratch buffers)"]
        MIX["CompiledAudioPlan\n(Mixer DAG + ConstantPowerPan)"]
        CMP -->|"SPSC SwapPlaylistPlan"| AE
        AE -->|"primeFromSample / renderAdd"| SS
        SS -->|"additive L/R + gain * pan"| MIX
    end
```

## Decisions

### 1. Signalsmith Stretch Integration & Zero-Allocation RT Wrapper

- **Dependency & Pinning (`CMakeLists.txt`)**:
  - Add `FetchContent_Declare(signalsmith_stretch GIT_REPOSITORY https://github.com/Signalsmith-Audio/signalsmith-stretch.git GIT_TAG <pinned-tag-or-commit> GIT_SHALLOW TRUE)` into the shared `${FETCHCONTENT_BASE_DIR}` (`.deps`), pinning to a specific verified release tag or commit hash (e.g., `v1.1.0` or the latest stable tag confirmed on the remote during apply).
  - Expose `${signalsmith_stretch_SOURCE_DIR}` as a `PRIVATE` include directory on `leeos_engine` (header-only C++, MIT license, zero external dependencies, cross-platform Linux + Windows).
- **Pre-Allocation & Sample-Rate Configuration (`StftStretcher`)**:
  - Add `explicit StftStretcher(double sampleRate = 48000.0)` and `void prepare(double sampleRate)` (called off-thread in constructor and in `compilePlaylistPlan(..., double sampleRate)`).
  - Internally hold `signalsmith::stretch::SignalsmithStretch<float> stretch_`, configured via `stretch_.presetDefault(2, static_cast<float>(sampleRate_))` during construction/`prepare`, plus fixed-size `std::array<float, kChunkCap>` stereo input/output scratch buffers (`kChunkCap = 2048` frames) and two `float*[2]` pointer tables.
  - Because `SignalsmithStretch<float>::presetDefault` allocates all FFT, STFT, and phase-locking buffers up front, `reset()`, `seek()`, `setTransposeSemitones()`, and `process()` perform **zero heap allocations** on the real-time thread.
- **0 ms Read-Ahead Priming (`primeFromSample`) & Block-Size Invariance (`renderAdd`)**:
  - Signalsmith Stretch has known `inputLatency()` and `outputLatency()`.
  - In `primeFromSample(sample, startFrame, stretchRatio, pitchSemitones)`:
    1. Call `stretch_.reset()` and `stretch_.setTransposeSemitones(clampedPitch)`.
    2. Compute the pre-roll window in RAM starting at `startFrame - inputLatency` (zero-padding before frame `0` via linear interpolation helper) and call `stretch_.seek(...)` (or feed `inputLatency` + `outputLatency` read-ahead frames through fixed scratch chunks) so the very first sample emitted by `renderAdd` aligns to `startFrame` with **0 ms effective clip latency**.
    3. Track fractional `analysisPos_` (in source frames) and `outputSampleCount_` in `double` precision.
  - In `renderAdd(...)`:
    - Process in deterministic fixed internal sub-blocks (e.g., `kProcessStep = 128` or exact `stretch_.outputLatency()`-safe fixed sub-chunks into a small pre-allocated stereo output ring buffer `kOutputRingSize = 8192`) so that `renderAdd` produces **bit-identical / block-size-invariant (`< 1e-6f`)** output regardless of whether the host callback requests 64, 127, 128, 256, or 512 frames!
    - **Why a fixed internal hop/chunk ring around `stretch_.process`?** Calling `stretch_.process(in, round(N / ratio), out, N)` directly with varying `N` causes integer rounding of `inputSamples` to differ between `N = 64` and `N = 127`, breaking block-size invariance. Draining `stretch_.process` in a fixed internal output quantum (e.g., `kInternalOutChunk = 256` frames, accumulating fractional `analysisPos_` error across quanta) into a pre-allocated circular ring guarantees exact block-size invariance (`< 1e-6f`) AND zero RT allocations.
    - Apply `gainLinear * panL` / `gainLinear * panR` additively into `outL`/`outR`.
  - **Multi-Loop Wrap Continuity**:
    - `AudioEngine::processBlock` already tracks `ac.wasPlaying` and `ac.lastLoopIdx` per `CompiledAudioClipRuntime`, re-invoking `ac.stretcher->primeFromSample(*ac.sample, startFrame, effStretch, ac.pitchSemitones)` on clip entry and on every Song-loop wrap (`ac.lastLoopIdx != loopIdx`).
- **Alternatives Considered**:
  - *Rubber Band Library*: GPLv2 (commercial license required for MIT/proprietary compatibility) and heavier build dependency. Rejected in favor of MIT header-only `signalsmith-stretch`.
  - *Direct variable-size `stretch_.process` per callback*: Breaks block-size invariance across irregular block sizes (`127`, `64`, `512`). Rejected in favor of fixed-quantum internal stepping into a pre-allocated ring.

### 2. FL-Style Synced `[AUDIO]` Channel Rack Rows

- **Data Model (`ChannelModel` & `PlaylistClip`)**:
  - Add `enum class ChannelKind : uint8_t { Sampler = 0, InstrumentPlugin = 1, AudioClip = 2 };` in `src/model/ProjectState.h` (or `src/engine/AudioTypes.h`).
  - Add to `ChannelModel`:
    - `ChannelKind kind = ChannelKind::Sampler;`
    - `std::string linkedAudioSamplePath;` (canonical key linking to all Playlist Audio clips with `clip.samplePath == ch.linkedAudioSamplePath`).
    - `uint32_t linkedAudioClipId = 0;` (optional primary clip ID for quick jump/focus).
  - Add `float pan = 0.0f;` (`[-1.0f, +1.0f]`) to `PlaylistClip` and `CompiledAudioClipRuntime`.
  - Add `bool soloMuted = false;` (or pass channel solo/mute state into `compilePlaylistPlan`) to `CompiledAudioClipRuntime` so Channel Rack `S`olo and `M`ute apply seamlessly to Playlist Audio clips during Song playback alongside Pattern channels.
- **FL-Accurate Linking Rule (1 `[AUDIO]` Channel per Unique Audio Source Path)**:
  - Whenever an Audio clip is added to the Playlist (`cmd::AddAudioClip`, OS/Browser drop onto Playlist, `gf` from Playlist, or `stopRecordingAndImportClip`):
    1. Search `channels_` for an existing `ChannelModel` with `kind == ChannelKind::AudioClip && linkedAudioSamplePath == clip.samplePath`.
    2. If found: sync the new clip's initial `targetInsert`, `gainDb`, `pan`, and `muted` (if the rack channel is muted) from that existing `[AUDIO]` channel so all instances of the same audio source stay consistent, and update `linkedAudioClipId` if `0`.
    3. If not found and `channels_.size() < kMaxChannels`: append a new `ChannelModel` with `kind = ChannelKind::AudioClip`, `name = filename stem`, `samplePath = clip.samplePath`, `linkedAudioSamplePath = clip.samplePath`, `linkedAudioClipId = clip.id`, `targetInsert = clip.targetInsert`, `gainDb = clip.gainDb`, `pan = clip.pan`, `mute = clip.muted`.
  - **Rationale**: Mirrors FL Studio's Audio Clip generator model — placing the same vocal stem or drum loop 8 times on the Playlist creates **one** `[AUDIO]` Channel Rack row rather than cluttering the rack with 8 duplicate rows, and editing that row's insert/volume/pan/mute/solo controls all linked instances uniformly.
- **Bidirectional Control Synchronization**:
  - **Channel Rack -> Playlist**: When `SetChannelInsert`, `CycleChannelInsert`, `SetFaderDb`, `NudgeFaderDb`, `SetPan`, `NudgePan`, `ToggleMute`, or `ToggleSolo` targets a `ChannelKind::AudioClip` channel:
    - Update `targetInsert`, `gainDb`, `pan`, or `muted` on every `PlaylistClip` where `clip.kind == PlaylistClipKind::Audio && clip.samplePath == ch.linkedAudioSamplePath`.
    - Call `rebuildAndPushPlaylistPlan()`.
    - When `ToggleSolo` runs on *any* channel, also call `rebuildAndPushPlaylistPlan()` if any `AudioClip` channel exists, so `CompiledAudioClipRuntime` reflects the global `anyChannelSoloed` state.
  - **Playlist -> Channel Rack**: When `SetClipRoute` (`:cliproute`) or `SetClipGain` (`:clipgain`) runs on a Playlist Audio clip:
    - Update the linked `[AUDIO]` channel's `targetInsert` / `gainDb` and propagate to sibling clips sharing `linkedAudioSamplePath`, then `rebuildAndPushPlaylistPlan()`.
  - **AudioEngine Audio Clip Panning**:
    - In `AudioEngine::processBlock`, compute `const PanGains pg = ConstantPowerPan::compute(ac.pan);` and pass `pg.left, pg.right` into both `ac.stretcher->renderAdd(...)` and the non-stretched linear interpolation loop.
- **Channel Rack UI & Step-Edit Guard**:
  - `ChannelRackPane::ChannelSnapshot` adds `ChannelKind kind = ChannelKind::Sampler;`.
  - On `ChannelKind::AudioClip` rows:
    - Hide the Cut Self (`C`) button (not applicable to Playlist Audio clips) while keeping label, insert badge (`M`/`I#`), `M`ute, and `S`olo.
    - Replace the 16-step sequencer grid with a clean rounded badge bar reading `[AUDIO CLIP · M]` or `[AUDIO CLIP · I5]` (highlighted with cursor border when focused). Clicking the badge bar focuses the Playlist pane.
    - Step-editing commands (`ToggleStep`, `SetStep`, `FillChannelSteps`, `OpenChannelPianoRoll` via `Enter`/`i`/`F`) targeting an `AudioClip` channel do NOT mutate `stepMask` or `pianoRoll`; instead they focus the Playlist pane (or show a non-blocking statusline hint: `"Audio Clip channel — edit clips in Playlist (:playlist)"`).
  - **Undoable Deletion**:
    - `ProjectState::deleteChannel(int ch)`: allow deleting a `ChannelKind::AudioClip` channel even when `channels_.size() == 1` (returning cleanly to 0 channels), while preserving the `channels_.size() <= 1` guard for non-`AudioClip` channels so existing unit tests (`test_engine_and_state.cpp`) remain 100% intact.
    - When deleting an `AudioClip` channel, erase all `PlaylistClip`s where `clip.kind == PlaylistClipKind::Audio && clip.samplePath == removed.linkedAudioSamplePath` within the same `undoStack_.pushUndo(captureSnapshot())` transaction so `u` restores both the channel and its Playlist clip(s).

### 3. Empty Channel Rack on Fresh App Startup

- **Constructor Seam**:
  - Keep `ProjectState(AudioEngine& engine, SampleLoader& loader, bool createDefaultChannels = true)` default argument unchanged so all existing headless tests continue starting with the 4-channel fixture.
  - In `src/main.cpp`, initialize `ProjectState state_{engine_, loader_, false};` so launching `leeos_daw` starts with **0 channels**.
- **Comprehensive Zero-Channel Hardening Audit**:
  - `AudioEngine`: `numActiveChannels_` starts at `0`; `SetActiveChannelCount` handles `0`; all channel loops (`0..numActiveChannels_`), MIDI note routing (`ch >= numActiveChannels_`), and `armedChannel_` guards safely skip when `0` and output clean silence.
  - `ModalInputRouter::clampCursor`: already computes `const int maxCh = std::max(1, ctx.numChannels) - 1;` (clamps to `0`). Audit all Channel Rack actions (`Enter`, `i`, `x`, `dd`, `yy`, `p`, `M`, `S`, `<`, `>`, `-`, `=`, `[[`, `]]`, `gf`, `gr`) when `ctx.numChannels == 0` so none emit out-of-bounds channel mutations; `gf` when `numChannels == 0` opens the Sample Picker in "add new channel" mode (or `LoadSampleNewChannel` on selection).
  - `ProjectState`: audit every command handler (`ToggleStep`, `SetStep`, `FillChannelSteps`, `LoadSample`, `DeleteChannel`, `CloneChannel`, `MoveChannel`, `OpenChannelPianoRoll`, `TriggerLiveNote`, `SetChannelInsert`, `CycleChannelInsert`, `SetFaderDb`, `NudgeFaderDb`, `SetPan`, `NudgePan`, `ToggleMute`, `ToggleSolo`, `SetCutSelf`, `SetChannelPitch`, `RenameChannel`, `captureSnapshot`, `restoreSnapshot`) for `channels_.empty()` early returns with zero UB.
  - `ChannelRackPane`: when `channels_.empty()`, draw a clean centered empty-state hint in the pane body: `"Empty Channel Rack — :add, gf, or drop audio files here"`, and ensure `mouseDown` / `mouseDrag` / `mouseWheelMove` / `filesDropped` / `itemDropped` handle `channels_.empty()` cleanly (dropping an audio file onto an empty rack creates Channel 1 via `cmd::LoadSampleNewChannel`).
  - `PianoRollPane` & `WorkspaceComponent`: guard all `state_.channels()[ch]` accesses with `ch >= 0 && ch < state_.channelCount()` and render a clean empty-state label in `PianoRollPane` if opened when `channelCount() == 0`.

### 4. Persistence & Backward Compatibility (`.leeos` v2 JSON & `UndoStack`)

- Extend `ChannelSnapshot` (`src/model/UndoStack.h`) with `ChannelKind kind = ChannelKind::Sampler;`, `std::string linkedAudioSamplePath;`, and `uint32_t linkedAudioClipId = 0;`.
- In `ProjectSerializer::toJsonString`:
  - Serialize `"kind"` (string `"sampler"`, `"instrument"`, or `"audio_clip"`), `"linkedAudioSamplePath"`, and `"linkedAudioClipId"` on each channel object.
  - Serialize `"pan"` on each Playlist clip object.
- In `ProjectSerializer::fromJsonString`:
  - If `"kind"` is absent (legacy v1 or earlier v2 files), infer `ChannelKind::InstrumentPlugin` if `instrumentPlugin.has_value()` else `ChannelKind::Sampler`.
  - Default `"linkedAudioSamplePath"` to `""`, `"linkedAudioClipId"` to `0`, and clip `"pan"` to `0.0f` when absent.

## Testability Seams & Verification Plan

| Layer | Seam / Harness | What Is Verified |
| --- | --- | --- |
| **DSP Unit** | `StftStretcher` pure C++20 class + `RtAllocGuard` (`tests/test_stft_stretch.cpp`) | Pitch preservation at 1.5x stretch, +7 st pitch shift, transient peak sharpness, stereo L/R phase coherence, 0 ms onset alignment (`< 64` frames), block-size invariance (`64, 127, 128, 256, 512` -> residual `< 1e-6f`), multi-loop re-priming, and **0 heap allocations** in `primeFromSample`/`renderAdd`. |
| **Model & Integration** | `ProjectState` + `AudioEngine` + `ManualSampleExecutor` + `ModalInputRouter` (`tests/test_playlist.cpp`, `tests/test_engine_and_state.cpp`, `tests/test_phase3_model.cpp`) | Auto-creation & reuse of `[AUDIO]` channels across `AddAudioClip` / drop / `gf` / recording import; bidirectional sync of insert/gain/pan/mute/solo & `:cliproute`/`:clipgain`; undoable `[AUDIO]` channel delete removing linked clips; `.leeos` v2 round-trip & legacy v1/v2 load; zero-channel startup (`createDefaultChannels = false`) across all router keys and Ex-commands producing clean silence. |
| **UI Offscreen Smoke** | `WorkspaceComponent` + `ChannelRackPane` + `PianoRollPane` offscreen `juce::Image` paint + simulated mouse/drop (`tests/test_ui_smoke.cpp`, zero real X11 windows) | `[AUDIO CLIP · M/I#]` badge rendering, step-edit guard on `[AUDIO]` rows, empty-rack centered hint rendering, and drag-drop onto an empty rack creating Channel 1. |
| **Golden Regression** | `HeadlessSessionRunner` (`tests/test_golden_regression.cpp`, `tests/test_phase2_golden.cpp`, `tests/test_phase3_golden.cpp`) | Regenerate `tests/golden/phase3_reference.bin` via `LEEOS_UPDATE_GOLDEN=1` after verifying block-size invariance; confirm Phase 1 & Phase 2 golden fixtures remain bit-identical (`< 1e-6f`). |
| **Headless Soak** | `tests/test_phase3_soak.cpp` | Multi-minute accelerated Song playback with Signalsmith Stretch + BPM changes + multi-loop wraps + `[AUDIO]` channel mutations + zero-channel transitions. |
| **4-Preset Sanitizer Matrix** | CMake presets: `default`, `asan-ubsan`, `tsan`, `radsan` | Zero memory/UB errors (`asan-ubsan`), zero data races (`tsan`), and zero real-time allocations/syscalls/locks inside `AudioEngine::processBlock` including Signalsmith Stretch (`radsan`). |

## Risks / Trade-offs

- **[Risk] Signalsmith Stretch internal allocation on unexpected sample-rate change or un-prepared instance** → Mitigation: Always pass `sampleRate` into `StftStretcher(sampleRate)` from `compilePlaylistPlan` (never call `presetDefault` on the audio thread) and verify with both `RtAllocGuard` and Clang `radsan`.
- **[Risk] Golden test regression on Phase 3 fixture** → Mitigation: Expected because the stretcher DSP output changes from naive 1024-pt vocoder to Signalsmith Stretch. Explicitly verify block-size invariance first, then regenerate `tests/golden/phase3_reference.bin` via `LEEOS_UPDATE_GOLDEN=1`, while asserting Phase 1 and Phase 2 golden tests stay bit-identical (`< 1e-6f`).
- **[Risk] Deleting last channel breaks existing unit test** → Mitigation: Allow `deleteChannel` down to 0 channels specifically for `ChannelKind::AudioClip` rows (and document clearly), while keeping existing non-`AudioClip` last-channel guard intact so `test_engine_and_state.cpp` stays 100% green.
- **[Risk] Zero-channel startup exposes subtle OOB indexing in UI or router** → Mitigation: Dedicated zero-channel unit + offscreen UI smoke tests run under `asan-ubsan` exercising every pane and modal command while `channelCount() == 0`.
