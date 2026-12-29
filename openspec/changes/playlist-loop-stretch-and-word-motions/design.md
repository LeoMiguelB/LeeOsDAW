# Design

## Context

See [proposal.md](proposal.md) for motivation. This design addresses four closely related Playlist and Vim navigation improvements against the current C++20/JUCE codebase (`HEAD` `816f78d`):
1. `AudioEngine::processBlock` (`src/engine/AudioEngine.cpp`) currently evaluates Song-mode Audio clips via a single `std::fmod(startTotal, songTicks)` window and a boolean `wasPlaying` flag, causing Loop 2+ silence for clips touching the loop boundary and dropped tail samples on blocks straddling `songTicks`. Meanwhile, `PlaylistModel::sliceClipAt` (`src/model/Playlist.cpp`) only updates `patternOffsetTicks` for Pattern clips and leaves `rightClip.sourceOffsetSamples` and both halves' `waveformPeaks` unchanged for Audio clips.
2. `ModalInputRouter` (`src/model/ModalInputRouter.h/.cpp`) is pure C++20 and decoupled from JUCE/UI via `GridContext`, making it ideal for adding pure token-query callbacks for `w`/`b`/`e` and `W`/`B`.
3. `PlaylistPane` (`src/ui/PlaylistPane.h/.cpp`) renders the cursor box and header text from snapshots pushed via `updateViewState` and already supports coalesced mouse undo transactions (`BeginUndoTransaction` / `CommitUndoTransaction`).
4. `ProjectState` (`src/model/ProjectState.h/.cpp`) owns clip mutations, waveform peak computation, undo snapshots, and `CompiledPlaylistPlan` publication to `AudioEngine`.

## Goals / Non-Goals

**Goals:**
- Guarantee bit-identical, glitch-free Audio clip playback across Loops 1, 2, 3+ in Song mode for both standard and STFT-stretched clips under any block size, with **zero heap allocations** on the RT audio thread.
- Make Audio clip slicing (`S`) acoustically continuous (accurate `sourceOffsetSamples`) and visually truthful (windowed 64-bin `waveformPeaks`), while keeping Phase 1–3 golden null tests `< 1e-6f`.
- Deliver pure C++20, unit-testable Vim word motions (`w`/`b`/`e` and `W`/`B`) with `[count]` and `VISUAL` support across all 5 panes while keeping Mixer `b` as FX bypass.
- Deliver truthful Playlist cut/slice affordances and FL-style keyboard/mouse Audio clip stretching (`T`, `{`/`}`, `:fit <bars>`, right-edge drag) with single-undo-step coalescing and automatic BPM locking.

**Non-Goals:**
- No transient/beat-slicing DSP or warp-marker UI inside Audio clips.
- No changes to the `StftStretcher` FFT/phase-vocoder algorithm itself (only re-priming on loop wraps and updating clip parameters).
- No changes to Pattern-mode step/Piano Roll scheduling or Mixer DAG topology.

## Architecture & Data Flow

```mermaid
flowchart LR
    Input["KeyInput / Mouse / Ex-Command (:fit)"] --> Router["ModalInputRouter (pure C++20)"]
    Ctx["GridContext token queries"] --> Router
    Router --> Cmds["ProjectCommand (StretchPlaylistClip / FitAudioClipBars / TogglePlaylistStretchMode / SlicePlaylistClip)"]
    Cmds --> State["ProjectState (Undo + Windowed Peaks + Multiplicative Stretch Math)"]
    State --> Plan["CompiledPlaylistPlan (CompiledAudioClipRuntime + lastLoopIdx)"]
    Plan -->|"Lock-free SPSC swap"| Engine["AudioEngine::processBlock (RT-safe loopIdx chunking)"]
    State --> UI["PlaylistPane (Cut Caret + [STRETCH] Badge + Right-Edge Drag)"]
```

## Decisions

### Decision 1: Song-Mode Audio Clip Multi-Loop Chunking (`AudioEngine::processBlock`)
- **Choice**: Mirror `songNoteEvents`'s `firstLoop` / `lastLoop` iteration for Audio clips in `AudioEngine::processBlock` and add `int64_t lastLoopIdx = -1;` to `CompiledAudioClipRuntime` (reset to `-1` alongside `wasPlaying = false` on transport stop/reset and `SetPlayheadTick`).
- **Details**:
  - Compute `firstLoop = floor(startTotal / songTicks)` and `lastLoop = floor((endTotal - 1e-9) / songTicks)`.
  - For each Audio clip `ac`, track `bool playedInBlock = false;`. Iterate `loopIdx` from `firstLoop` to `lastLoop`:
    - `loopOrigin = loopIdx * songTicks`
    - `absClipStart = loopOrigin + ac.startTick`, `absClipEnd = loopOrigin + ac.endTick`
    - Intersect `[startTotal, endTotal)` with `[absClipStart, absClipEnd)`. If empty, continue.
    - Compute exact `[startOff, endOff)` sample offsets within `[0, chunkSamples)` using `tps = clock_.ticksPerSample()`.
    - If `!ac.wasPlaying || ac.lastLoopIdx != loopIdx`:
      - Recompute initial sample position from `ac.sourceOffsetSamples` plus elapsed samples since `absClipStart` (accounting for `ac.sample->sampleRate / sampleRate_` for standard clips, or `/ effStretch` for STFT-stretched clips).
      - For STFT clips, call `ac.stretcher->primeFromSample(*ac.sample, startFrame, effStretch, ac.pitchSemitones)` (pre-allocated, zero heap allocs).
      - Set `ac.wasPlaying = true; ac.lastLoopIdx = loopIdx;`.
    - Render `renderN = endOff - startOff` samples into `dstL + startOff` / `dstR + startOff` and set `playedInBlock = true`.
  - After the `loopIdx` loop, if `!playedInBlock`, set `ac.wasPlaying = false; ac.lastLoopIdx = -1;`.
- **Alternative Considered**: Wrapping `readPos` with `fmod` inside the per-sample loop. Rejected because it breaks STFT phase-vocoder overlap-add state and fails for clips shorter than `songTicks` or with non-zero `startTick` / `sourceOffsetSamples`.

### Decision 2: Audio Clip Slicing Offset & Windowed 64-Bin `waveformPeaks`
- **Choice**: Extract a pure helper `computeWindowedWaveformPeaks(const SampleData& sample, int64_t offsetSamples, int64_t spanSamples)` (in `model/Playlist.h/.cpp` or `engine/SampleLoader.h/.cpp`) and extend `PlaylistModel::sliceClipAt(int trackIndex, int64_t sliceTick, double bpm = 120.0, double engineSampleRate = 48000.0)` (keeping default args so existing callers compile cleanly).
- **Details**:
  - For Audio clips with `sample != nullptr && sample->numFrames > 0`:
    - `leftSeconds = (leftDur / kPpqn) * (60.0 / bpm)`.
    - Effective stretch factor: if `stretchEnabled`, `effStretch = (originalBpm > 0.0 && bpm > 0.0) ? clamp((originalBpm / bpm) * stretchRatio, 0.25, 4.0) : clamp(stretchRatio, 0.25, 4.0)`; else `1.0`.
    - Sample advance: `deltaSamples = llround(leftSeconds * (sample->sampleRate > 0 ? sample->sampleRate : engineSampleRate) / effStretch)`.
    - `rightClip.sourceOffsetSamples = clamp(c->sourceOffsetSamples + deltaSamples, 0, sample->numFrames)`.
    - Compute each half's `spanSamples` from its durationTicks, `bpm`, `sample->sampleRate`, and `effStretch`, then recompute both halves' 64-bin `waveformPeaks` strictly over `[sourceOffsetSamples, min(numFrames, sourceOffsetSamples + spanSamples))`.
  - `ProjectState` passes `bpm_` and `engine_.sampleRate()` when executing `cmd::SlicePlaylistClip`.
- **Alternative Considered**: Storing sub-window indices and computing peaks on the UI thread during `paint()`. Rejected to keep `paint()` O(64) and deterministic for offscreen UI tests.

### Decision 3: Pure C++20 Word Motion Seams in `GridContext` & `ModalInputRouter`
- **Choice**: Add minimal pure query callbacks to `GridContext` rather than passing `ProjectState` into `ModalInputRouter`:
  - `std::function<std::vector<PianoRollNote>(int ch)> readChannelNotes;` (or lightweight `next/prev/end` token query functions: `findPianoRollToken(int ch, int64_t tick, int dir, bool toEnd)` returning `std::optional<std::pair<int64_t, int>>` of `{tick, midiNote}`).
  - `std::function<std::optional<int64_t>(int track, int64_t tick, int dir, bool toEnd)> findPlaylistClipToken;`
  - Channel Rack already has `readStep(ch, step)` and `patternLength`, so `w`/`b`/`e` run directly on `readStep` with zero new callbacks!
- **Details**:
  - `ModalInputRouter` implements a shared helper `applyWordMotion(char key, int count, const GridContext& ctx)` called from both `handleNormal` and `handleVisual` (updating `visual_.end*` when in Visual mode).
  - **Channel Rack**:
    - `w`: next active step `> cursor_.step`; if none, next 4-step beat boundary `((step / 4) + 1) * 4` clamped to `patternLength - 1`.
    - `b`: previous active step `< cursor_.step`; if none, previous 4-step beat boundary `((step - 1) / 4) * 4` clamped to `0`.
    - `e`: if on an active step with an active step at `step + 1`, jump to last step of current contiguous active run; else find next active run after `step` and jump to its last step; fallback to end of current/next beat (`min(patternLength - 1, ((step / 4) + 1) * 4 - 1)`, or next beat end if already at beat end).
    - `W` / `B`: `step += +/- 4` per count, clamped to `[0, patternLength - 1]`.
  - **Piano Roll**:
    - `w`: earliest note with `startTick > cursor_.noteTick` (tie-break highest pitch or deterministic note order); snaps `cursor_.noteTick` and `cursor_.midiNote`. Fallback: next bar boundary `((noteTick / kTicksPerBar) + 1) * kTicksPerBar` clamped to pattern end.
    - `b`: latest note with `startTick < cursor_.noteTick`; snaps `cursor_.noteTick` and `cursor_.midiNote`. Fallback: previous bar boundary.
    - `e`: note end tick `max(n.startTick, ((n.startTick + n.durationTicks - 1) / snap) * snap)` for current/next note (strictly `> cursor_.noteTick`), snapping `cursor_.midiNote`. Fallback: bar end.
    - `W` / `B`: `noteTick += +/- kTicksPerBar` (`3840` ticks) per count.
  - **Playlist**:
    - `w` / `b`: next / prev clip `startTick` on `cursor_.playlistTrack` (fallback: next / prev bar `kTicksPerBar`).
    - `e`: end tick (snapped to last snap slot inside clip or `endTick - plSnap`, strictly `> cursor_.playlistTick`) of current/next clip on current track (fallback: bar end).
    - `W` / `B`: `playlistTick += +/- 4 * kTicksPerBar` per count.
  - **Browser**: `w` / `b` (and `W` / `B`) move `browserIndex += +/- 5` per count.
  - **Mixer**: bare `b` remains `cmd::ToggleFxBypass` (unchanged); `w` / `W` move `mixerStrip += 4 * count`; `B` moves `mixerStrip -= 4 * count`.
- **Alternative Considered**: Exposing `ProjectState` directly to `ModalInputRouter`. Rejected because `ModalInputRouter` must stay decoupled and pure C++20 for fast headless unit tests.

### Decision 4: Truthful Playlist Cut Indicator & FL-Style Audio Clip Stretching
- **Cut Indicator (`PlaylistPane`)**:
  - Pure static helper `PlaylistPane::findSliceableClipAt(const std::vector<PlaylistClip>& clips, int track, int64_t tick)` returns `const PlaylistClip*` iff `c.trackIndex == track && c.startTick < tick && tick < c.startTick + c.durationTicks`.
  - Pure static helper `PlaylistPane::formatCutHeaderBadge(int64_t tick)` formats `Cut @ Bar B.b (S)` (1-based bar `tick / kTicksPerBar + 1`, 1-based beat `(tick % kTicksPerBar) / kPpqn + 1`).
  - In `paint()`, when `focused_` and `findSliceableClipAt(...) != nullptr`, draw a high-contrast vertical cut line + top downward triangle/notch caret at `x = cursorLeftX` (exact `cursor_.playlistTick`) and append `Cut @ Bar B.b (S)` to the header.
- **FL-Style Stretch Toggle & Commands**:
  - Add `bool playlistStretchMode_ = false;` to `ProjectState` (exposed via `playlistStretchMode()`, mirrored in `GridContext::playlistStretchMode` and `PlaylistPane::stretchMode_`).
  - Add commands in `ProjectCommand.h`:
    - `cmd::TogglePlaylistStretchMode{}` (non-undoable UI mode toggle, bound to `T` in Playlist `NORMAL`).
    - `cmd::StretchPlaylistClip{int trackIndex; int64_t tick; int64_t deltaTicks;}` (bound to `[count]}` / `[count]{` always, and to `[count]>` / `[count]<` when `playlistStretchMode` is ON on an Audio clip, or dispatched by `ResizePlaylistClip` when `playlistStretchMode_` is ON for Audio clips).
    - `cmd::FitAudioClipBars{double targetBars;}` (parsed from `:fit <bars>` where `0.125 <= bars <= 256.0`).
    - `cmd::ResizeOrStretchPlaylistClipById{uint32_t clipId; int64_t newDurationTicks; bool stretch;}` (used by mouse right-edge drag inside `BeginUndoTransaction` / `CommitUndoTransaction`).
  - **Multiplicative Stretch Math** (pure helper `PlaylistModel::stretchAudioClipToDuration(PlaylistClip& clip, int64_t targetDurationTicks, double currentBpm)`):
    - `oldDur = max(240, clip.durationTicks)`, `currentRatio = clip.stretchEnabled ? clamp(clip.stretchRatio, 0.25f, 4.0f) : 1.0f`.
    - `rawNewRatio = currentRatio * (double(targetDurationTicks) / double(oldDur))`.
    - `clampedRatio = clamp(rawNewRatio, 0.25, 4.0)`.
    - `achievableDur = max<int64_t>(240, llround(double(oldDur) * (clampedRatio / double(currentRatio))))`.
    - Set `clip.stretchEnabled = true`, `clip.stretchRatio = float(clampedRatio)`, `clip.durationTicks = achievableDur`, `clip.durationManuallyEdited = true`, preserve `clip.pitchSemitones`, and if `clip.originalBpm <= 0.0 && currentBpm > 0.0` stamp `clip.originalBpm = currentBpm`.
  - **Mouse Right-Edge Drag (`PlaylistPane`)**:
    - Pure hit-test helper `PlaylistGridGeometry::hitTestClipRightEdge(int px, int clipRightX, int rightEdgePx = 6)`.
    - In `mouseDown`, if clicking within `6px` of a clip's right edge, enter right-edge resize/stretch drag mode (`resizingClipId_`), dispatch `BeginUndoTransaction{}`, update duration on `mouseDrag` (snapped to `playlistSnapTicks_`, minimum `240` ticks) dispatching trim or stretch according to `stretchMode_`, and dispatch `CommitUndoTransaction{}` on `mouseUp`.

## Verification & Testability Seams

- **Pure C++20 Unit-Test Seams (no audio/MIDI/X11)**:
  - `PlaylistModel::sliceClipAt` & `computeWindowedWaveformPeaks` & `stretchAudioClipToDuration` tested directly in Catch2.
  - `ModalInputRouter` word motions (`w`/`b`/`e`/`W`/`B`), counts, Visual extension, Mixer `b` preservation, Playlist `T`/`{`/`}` tested via synthetic `KeyInput` + `GridContext` in `tests/test_modal_input.cpp`.
  - `CommandParser::parse(":fit <bars>")` tested in `tests/test_command_parser.cpp`.
  - `ProjectState` stretch toggle, undo/redo coalescing, BPM-lock stamping, and sliced waveform peaks tested in `tests/test_project_state.cpp`.
- **Headless Engine & Regression Verification**:
  - `tests/test_playlist_engine.cpp`: Multi-loop regression tests running Song-mode Audio clips (standard and STFT-stretched) for 3 full loops across uneven block sizes (`127`, `128`, `512`), asserting Loop 1 == Loop 2 == Loop 3 within floating-point tolerance, zero RT heap allocations (`ScopedAllocCounter`), and finite output.
  - Golden-render null tests (Phase 1–3) verified `< 1e-6f`.
- **Offscreen UI Smoke Tests (zero real X11 windows)**:
  - `tests/test_ui_smoke.cpp`: Exercise `PlaylistPane` offscreen `juce::Image` rendering and parity helpers (`findSliceableClipAt`, `formatCutHeaderBadge`, `simulateClipRightEdgeDrag` in trim vs stretch mode, `[STRETCH]` header badge) without creating any OS window.
- **4-Preset Sanitizer Verification Matrix**:
  - Run full CTest suite across `default`, `asan-ubsan`, `tsan`, and `rt-alloc-check` presets.

## Risks / Trade-offs

- **[STFT transient/phase boundary at loop wrap]** → Re-priming via `StftStretcher::primeFromSample` on every new `loopIdx` guarantees deterministic, phase-consistent Loop 1 == Loop 2 == Loop 3 output with zero heap allocations.
- **[Floating-point drift at exact loop wrap tick]** → Using `std::floor((endTotal - 1e-9) / songTicks)` and clamping sample offsets to `[0, chunkSamples]` (matching `songNoteEvents`) prevents off-by-one missed or double-rendered samples.
- **[Interactive stretch hitting 0.25x or 4.0x clamp]** → Clamping `durationTicks` to the exact achievable ratio boundary keeps visual clip length and audible audio duration strictly synchronized.
- **[Mixer `b` conflict with word motion]** → Explicitly keeping bare `b` as FX bypass in Mixer and binding `w`/`W`/`B` to 4-strip jumps avoids breaking existing Mixer muscle memory.
