# Proposal

## Why

LeeOsDAW's current real-time time-stretcher uses a naive 1024-point Hann phase vocoder that smears transients and loses stereo phase coherence on drums and full mixes, Playlist Audio clips have no FL-style representation in the Channel Rack for unified routing/gain/pan/mute/solo control, and fresh GUI launches pre-populate four placeholder channels (`Kick`, `Snare`, `Hat`, `808`) instead of opening with a clean empty Channel Rack. Upgrading the stretcher to Signalsmith Stretch, syncing Playlist Audio clips to dedicated `[AUDIO]` Channel Rack rows, and launching fresh desktop sessions with an empty Channel Rack brings LeeOsDAW's audio quality and daily-driver FL workflow up to studio standard.

## What Changes

1. **Signalsmith Stretch DSP Engine Upgrade (`signalsmith-stretch`, MIT)**:
   - Fetch `signalsmith-stretch` (MIT license, header-only C++ with zero external dependencies) via CMake `FetchContent` into the shared `.deps` directory, pinned to a specific release tag/commit for reproducible Linux and Windows builds.
   - Replace the naive 1024-point phase-vocoder internals of `StftStretcher` (`src/engine/StftStretcher.h/.cpp`) with Signalsmith Stretch's `presetDefault(2, sampleRate)` (multi-band phase-locking, stereo coherence, crisp transient preservation) while keeping the public RT-safe `primeFromSample` / `renderAdd` / `reset` interface and pre-allocating all internal buffers off the audio thread so `renderAdd` performs **0 heap allocations** (verified by `RtAllocGuard` and Clang `radsan`).
   - Preserve **0 ms effective clip latency** via RAM read-ahead priming (`seek` / pre-roll in `primeFromSample`) and full multi-loop wrap continuity (`lastLoopIdx` re-priming in `AudioEngine`).
   - Regenerate the Phase 3 golden binary fixture (`tests/golden/phase3_reference.bin`) via `LEEOS_UPDATE_GOLDEN=1` after verifying block-size invariance (`< 1e-6f` for stretcher unit tests and `< 5e-3f` for Phase 3 block-midpoint automation), while confirming Phase 1 and Phase 2 golden fixtures remain bit-identical (`< 1e-6f`).

2. **FL-Style Synced `[AUDIO]` Channel Rack Rows for Playlist Audio Clips**:
   - Extend `ChannelModel` with `ChannelKind { Sampler, InstrumentPlugin, AudioClip }` and audio-clip linkage metadata (`linkedAudioClipId` / `linkedAudioSamplePath`), persisted cleanly in `.leeos` `schemaVersion: 2` JSON and `UndoStack` snapshots with backward compatibility for existing v1/v2 project files.
   - Automatically create a synced `[AUDIO]` channel row in the Channel Rack whenever an Audio clip is added to the Playlist (`cmd::AddAudioClip`, OS/Browser drag-drop onto Playlist, `gf` from Playlist, or `stopRecordingAndImportClip`), linked 1-to-1 per unique audio source path (or per clip when explicitly unlinked/cloned), so duplicate placements of the same audio file share one `[AUDIO]` rack row just like FL Studio's Audio Clip generator.
   - Add stereo pan (`PlaylistClip::pan`) to Playlist Audio clips and bidirectionally synchronize `[AUDIO]` channel controls (`<`/`>` / `:route`, `M`ute, `S`olo, `-`/`=` / `:vol`, `[[`/`]]` / `:pan`) with linked Playlist Audio clips (and vice versa when `:cliproute` / `:clipgain` runs).
   - Render `[AUDIO]` rows in `ChannelRackPane` with a clean `[AUDIO CLIP · M/I#]` badge bar instead of 16-step sequencer buttons; invoking step-editing actions (`Enter`, `i`, `F`, step clicks) on an `[AUDIO]` row either focuses the Playlist or displays a non-blocking statusline hint without mutating step masks.
   - Deleting an `[AUDIO]` channel removes its linked Playlist Audio clip(s) atomically and undoably (allowed even when it is the sole channel in the rack).

3. **Empty Channel Rack on Fresh App Startup**:
   - Keep `ProjectState(AudioEngine&, SampleLoader&, bool createDefaultChannels = true)` so all existing headless unit, soak, and golden tests remain 100% intact.
   - Pass `createDefaultChannels = false` in `src/main.cpp` so launching the desktop GUI starts with **0 channels** in the Channel Rack.
   - Audit and harden every `channels_.empty()` path across `ProjectState`, `ModalInputRouter` (`clampCursor` when `numChannels == 0`), `ChannelRackPane` (render centered empty-state hint: `"Empty Channel Rack — :add, gf, or drop audio files here"`), `PianoRollPane`, `WorkspaceComponent`, and `AudioEngine` (`numActiveChannels_ == 0` outputs clean silence with zero OOB/UB under ASan/UBSan).

## Capabilities

### New Capabilities

_(None — all requirements refine existing capabilities.)_

### Modified Capabilities

- `realtime-stretch`: Upgrade the real-time stretcher backend to Signalsmith Stretch (`presetDefault(2, sampleRate)`) with multi-band phase-locking, stereo coherence, crisp transient preservation, 0 ms read-ahead priming, multi-loop wrap continuity, and verified zero RT heap allocations.
- `channel-rack`: Support FL-style synced `[AUDIO]` Channel Rack rows (`ChannelKind::AudioClip`) with bidirectional Playlist Audio clip control sync, `[AUDIO CLIP · M/I#]` badge bar rendering, undoable linked-clip deletion, and empty-rack (0-channel) startup with hardened zero-channel navigation and empty-state UI.
- `playlist-arrangement`: Add stereo pan to Playlist Audio clips, automatically create/link `[AUDIO]` Channel Rack rows on all Audio clip creation paths, and synchronize `:cliproute` / `:clipgain` / mute / solo / pan bidirectionally with linked `[AUDIO]` channels.
- `project-persistence`: Persist `ChannelKind`, audio-clip link metadata, and `PlaylistClip::pan` in `.leeos` `schemaVersion: 2` JSON and `UndoStack` snapshots with full backward compatibility when loading existing v1/v2 files.

## Impact

- **Build & Dependencies**: `CMakeLists.txt` adds `FetchContent` for `signalsmith-stretch` (MIT, header-only) into `.deps` and exposes its include directory to `leeos_engine`.
- **Engine & DSP**: `src/engine/StftStretcher.h/.cpp`, `src/engine/AudioEngine.cpp` (stereo pan on Audio clips, `numActiveChannels_ == 0` audit, multi-loop re-priming).
- **Model & Serialization**: `src/model/Playlist.h/.cpp`, `src/model/ProjectState.h/.cpp`, `src/model/UndoStack.h`, `src/model/ProjectSerializer.cpp`, `src/model/ModalInputRouter.cpp`.
- **UI & App Entry**: `src/ui/ChannelRackPane.h/.cpp`, `src/ui/PianoRollPane.cpp`, `src/ui/WorkspaceComponent.cpp`, `src/main.cpp`.
- **Tests & Fixtures**: `tests/test_stft_stretch.cpp`, `tests/test_phase3_golden.cpp`, `tests/golden/phase3_reference.bin` (regenerated), `tests/test_playlist.cpp`, `tests/test_engine_and_state.cpp`, `tests/test_ui_smoke.cpp`, `tests/test_phase3_model.cpp`.
- **Documentation**: Both `docs/wiki/` (deep reference) and task-based docs (`docs/index.md`, `docs/keywords.md`, `docs/workflows/`) plus `README.md`.
