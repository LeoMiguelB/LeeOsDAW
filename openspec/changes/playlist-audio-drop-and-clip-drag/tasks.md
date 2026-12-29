# Tasks

## 1. Playlist Geometry, Move Command & Master Default Routing

- [x] 1.1 Add pure C++20 `PlaylistGridGeometry` (`pointToSlot`, `snapDraggedClipTick`), `PlaylistModel::moveClip(uint32_t id, int trackIndex, int64_t startTick)`, and `PlaylistClip` fields (`waveformPeaks`, `hasWaveformPeaks`, `pendingDecode`, default `targetInsert = 0`) in `src/model/Playlist.h/.cpp`; add `cmd::MovePlaylistClip` in `src/model/ProjectCommand.h` and change `:clip audio` omitted `[ins]` default to `Master` (`0`) in `src/model/CommandParser.cpp`. Verify with unit tests in `tests/test_playlist.cpp` and `tests/test_phase3_model.cpp`.

## 2. Async Audio Clip Decoding & Waveform Peak Generation

- [x] 2.1 Add `AudioClipLoadResult`, `SampleLoader::loadAudioClipAsync(uint32_t clipId, const std::string& path)`, and `drainCompletedAudioClips()` in `src/engine/SampleLoader.h/.cpp` (reusing `ISampleDecodeExecutor` and `buildPreviewInfo`). Verify metadata, 64-bin waveform scaling, and decode error reporting via `ManualSampleExecutor` in `tests/test_clock_and_sampler.cpp`.
- [x] 2.2 Update `ProjectState` (`src/model/ProjectState.h/.cpp`) so `AddAudioClip` inserts an immediate placeholder clip routed to `c.targetInsert` (default `Master (0)`), resolves asynchronously in `pollSampleLoader()` (computing `durationTicks`, `waveformPeaks`, caching `SampleData`, rebuilding `CompiledPlaylistPlan`, or removing the placeholder and surfacing an error on failure), computes `waveformPeaks` on restored `.leeos` clips, and handles undoable `cmd::MovePlaylistClip`. Update `tests/test_phase3_golden.cpp`, `tests/test_phase3_soak.cpp`, and `tests/test_plugin_sandbox.cpp` to pump loader after `AddAudioClip`; verify async lifecycle, error cleanup, and undoable moves in `tests/test_engine_and_state.cpp`.

## 3. Context-Aware Sample Picker for Playlist

- [x] 3.1 Extend `SamplePickerModel` (`src/model/SamplePickerModel.h/.cpp`) with `SamplePickerTargetKind` (`Channel` / `Playlist`) and `openForPlaylist(int track, int64_t tick, ...)`: `Enter` emits `cmd::AddAudioClip{track, tick, path, kMasterNodeId}` and closes, `Ctrl+Enter` emits `AddAudioClip`, advances `playlistTrack`, and stays open, and `Shift+Enter` emits `AddAudioClip` on `track + 1` and closes. Update `ModalInputRouter.cpp` and `ProjectCommand.h` so `gf` / `:pick` opened from focused Playlist passes the Playlist target. Verify with unit tests in `tests/test_sample_picker.cpp` and `tests/test_vim_router.cpp`.

## 4. Drag-and-Drop, Waveforms, Clip Drag-to-Move & Workspace Wiring

- [x] 4.1 Update `BrowserPane` (`src/ui/BrowserPane.h/.cpp`) to initiate `"leeos_audio:" + path` dragging via `DragAndDropContainer` once pointer movement exceeds `4 px`, moving single-click activation to `mouseUp` when not dragging. Make `WorkspaceComponent` (`src/ui/WorkspaceComponent.h/.cpp`) inherit `juce::DragAndDropContainer`, wire Playlist-targeted `SamplePickerOverlay` (`-> Playlist Trk N · Bar B`, action legend) and `IFileDialogBackend` (`Ctrl+o` / `:pick os` drops `AddAudioClip` onto Playlist cursor), and add headless `simulatePlaylistFileDrop`, `simulateChannelRackFileDrop`, and `simulatePlaylistClipDrag` helpers.
- [x] 4.2 Implement `FileDragAndDropTarget` and `DragAndDropTarget` on `PlaylistPane` (`src/ui/PlaylistPane.h/.cpp`) with snap-aligned ghost preview and multi-file consecutive track stacking, render 64-bin normalized waveforms inside Audio clips (plus pending decode label), and add non-destructive click-vs-drag-to-move (`4 px` threshold, grab-offset preservation, ghost outline, undoable `cmd::MovePlaylistClip`). Implement `FileDragAndDropTarget` and `DragAndDropTarget` on `ChannelRackPane` (`src/ui/ChannelRackPane.h/.cpp`) to replace hovered rows or append new channel(s) named from the file stem below the last row. Verify offscreen `1280x720` smoke tests in `tests/test_ui_smoke.cpp` (zero real X11 windows).

## 5. Docs (Both Sets)

- [x] 5.1 Update BOTH `docs/wiki/` (`Playlist-and-Stretch.md`, `Modes-and-Keybindings.md`, `Ex-Commands-Reference.md`, `Home.md`) AND task-based docs (`docs/index.md`, `docs/keywords.md`, `docs/workflows/arrange-a-song.md`, `docs/workflows/make-a-beat.md`, `docs/workflows/navigate-and-customize.md`), plus `README.md`, with Mermaid diagrams only (zero ASCII art) covering OS/Browser drag-and-drop onto Playlist and Channel Rack, context-aware `gf` in Playlist, `Master` default routing, async waveform clips, and mouse drag-to-move (plus terminal FE XDND note). Verify all markdown links resolve cleanly.

## 6. Verification Matrix

- [x] 6.1 Build and pass all four CMake presets (`default`, `radsan`, `asan-ubsan`, `tsan`), confirming Phase 1–3 golden null tests remain `< 1e-6f`, soak tests pass, zero RT violations/races/leaks/UB occur in new code (noting known pre-existing ASan libX11 leak in `[readouts][editor]` separately if it recurs), and `openspec validate "playlist-audio-drop-and-clip-drag" --strict` passes.

## Workflow follow-up

- Sync delta specs and archive `playlist-audio-drop-and-clip-drag` once implementation and verification checks pass.
