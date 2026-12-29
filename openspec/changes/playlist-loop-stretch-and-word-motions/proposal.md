# Proposal

## Why

Song-mode Playlist arrangement in LeeOsDAW currently has four workflow and playback gaps that disrupt daily FL-style + Vim production:
1. Audio clips that span or touch the Song loop boundary go silent on Loop 2+ because `AudioEngine::processBlock` evaluates Audio clips with a single `std::fmod` window instead of iterating `loopIdx` like `songNoteEvents`, and slicing an Audio clip (`S`) leaves the right half starting at sample `0` with stale full-sample `waveformPeaks`.
2. Modal Vim navigation lacks `w` / `b` / `e` (musical token) and `W` / `B` (grid chunk) word motions across panes, forcing slow repeated `h`/`l` stepping.
3. The Playlist cursor box gives no visual indication of where `S` will actually cut a clip (or whether the cursor is on a non-sliceable edge/empty space).
4. Time-stretching an Audio clip on the Playlist requires typing `:stretch <id> on <ratio>` instead of FL-style direct keyboard/drag stretching (`T` toggle, `{` / `}` 1-key stretch, `:fit <bars>`).

## What Changes

- **Playlist Audio Clip Multi-Loop Playback & Truthful Audio Slicing**:
  - Update `AudioEngine::processBlock` so Song-mode Audio clips iterate `loopIdx` from `firstLoop` to `lastLoop` (matching `songNoteEvents`), track `lastLoopIdx` on `CompiledAudioClipRuntime`, split audio chunks cleanly across the `songTicks` loop wrap boundary, and reset `readPos` or re-prime `StftStretcher::primeFromSample` on every new loop wrap for both standard and STFT-stretched clips.
  - Update Audio clip slicing (`S` / `PlaylistModel::sliceClipAt` + `ProjectState`) to advance `rightClip.sourceOffsetSamples` by the sliced duration (accounting for active `stretchRatio`, BPM-locked effective stretch, and sample rate) and recompute each half's 64-bin `waveformPeaks` from its exact `[sourceOffsetSamples, sourceOffsetSamples + spanSamples)` sample window.
- **Vim Word Motions (`w` / `b` / `e` and `W` / `B`)**:
  - Add pure C++20 token-query helpers to `GridContext` so `ModalInputRouter` implements counted `w` / `b` / `e` (musical token jumps with grid fallback) and `W` / `B` (fixed grid-chunk jumps) in both `NORMAL` and `VISUAL` modes across Channel Rack, Piano Roll (snapping `cursor_.midiNote` to the landed note's pitch), Playlist, Browser (`w`/`b` 5-row jumps), and Mixer (preserving bare `b` as FX bypass while binding `w`/`W`/`B` to 4-strip jumps).
- **Truthful Playlist Cut / Slice Indicator**:
  - Render a high-contrast vertical cut line and top notch caret on the exact left edge (`cursor_.playlistTick`) of the Playlist cursor box, plus `Cut @ Bar B.b (S)` in the Playlist header, strictly when `focused_` and `cursor_.playlistTick` lies inside a sliceable clip (`c.startTick < tick && tick < c.startTick + c.durationTicks`).
- **Keyboard-Centric FL-Style Audio Clip Stretching on Playlist**:
  - Add an FL-style Playlist Stretch Toggle (`T` in Playlist `NORMAL` + `[STRETCH]` header badge) so `[count]>` / `[count]<` and mouse right-edge drag on Audio clips (coalesced as a single undo transaction) time-stretch when ON and trim non-destructively when OFF.
  - Add direct 1-key Audio clip stretch bindings (`[count]}` / `[count]{`) that always stretch longer/shorter by `count * playlistSnapTicks` (undoable) regardless of the Stretch Toggle state.
  - Add `:fit <bars>` (`0.125..256.0`) to snap the Audio clip under the Playlist cursor to an exact bar length (undoable).
  - Use pitch-preserving STFT stretching (`stretchEnabled = true`, preserving `pitchSemitones`), multiplicative scaling (`newRatio = clamp(currentRatio * newDur / oldDur, 0.25f, 4.0f)`) with `durationTicks` clamped to the achievable `[0.25x, 4.0x]` range, and automatic `originalBpm = currentBpm` stamping when `originalBpm == 0.0` so stretched clips stay tempo-locked across subsequent `:bpm` changes.

## Capabilities

### New Capabilities
<!-- None: all behavioral additions extend existing durable capabilities. -->

### Modified Capabilities
- `playlist-arrangement`: Add multi-loop Song-mode Audio clip playback across loop wraps, sample-offset + windowed-waveform Audio clip slicing, truthful Playlist Cut / Slice visual indicator, FL-style Stretch Toggle (`T`) + right-edge drag stretching, direct `{`/`}` stretching, and `:fit <bars>`.
- `realtime-stretch`: Add multi-loop STFT stretcher re-priming on song wrap boundaries, multiplicative interactive stretch ratio scaling clamped to `[0.25x, 4.0x]`, and automatic `originalBpm` stamping on interactive stretch for live BPM-lock continuity.
- `vim-workspace`: Add counted `w`/`b`/`e` musical-token motions and `W`/`B` grid-chunk motions across Channel Rack, Piano Roll, Playlist, Browser, and Mixer (preserving Mixer `b` as FX bypass), plus Playlist `T`, `{`, `}` bindings and `:fit <bars>` Ex-command.

## Impact

- **Engine & RT Audio**: `src/engine/AudioEngine.cpp` (`processBlock` Audio clip loop), `src/model/Playlist.h` (`CompiledAudioClipRuntime::lastLoopIdx`). Zero heap allocations on the audio thread preserved.
- **Model & Commands**: `src/model/Playlist.h/.cpp` (audio slice offset/waveform helper, stretch-resize math), `src/model/ProjectCommand.h`, `src/model/CommandParser.cpp` (`:fit <bars>`), `src/model/ModalInputRouter.h/.cpp` (`GridContext` query hooks, `w`/`b`/`e`/`W`/`B`, `T`/`{`/`}`), `src/model/ProjectState.h/.cpp` (stretch toggle state, slice waveform recomputation, stretch commands, undo transactions).
- **UI**: `src/ui/PlaylistPane.h/.cpp` (cut caret & header badge, `[STRETCH]` badge, right-edge clip drag in trim/stretch modes), `src/ui/WorkspaceComponent.cpp` (`makeGridContext()` token query wiring).
- **Tests & Docs**: `tests/test_playlist_engine.cpp`, `tests/test_modal_input.cpp`, `tests/test_command_parser.cpp`, `tests/test_project_state.cpp`, `tests/test_ui_smoke.cpp`, plus both `docs/wiki/` and task-based `docs/` (`docs/index.md`, `docs/keywords.md`, `docs/workflows/`) and `README.md`.
