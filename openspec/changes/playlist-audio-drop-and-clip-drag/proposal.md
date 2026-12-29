# Proposal

## Why

Dragging audio files into the Playlist (and dragging existing clips across the timeline) is a core FL Studio arrangement workflow that is currently missing from LeeOsDAW. Today, neither `PlaylistPane` nor `ChannelRackPane` accepts OS or internal drag-and-drop, the `gf` floating Sample Picker always targets the Channel Rack even when the Playlist is focused, `AddAudioClip` decodes synchronously on the UI thread, Audio clips render as flat rectangles without waveforms, and existing Playlist clips cannot be dragged to move with the mouse.

## What Changes

- **Three unified audio drop paths**:
  - **External OS drag-and-drop** onto `PlaylistPane` (snap-aligned ghost preview, multi-file stacking on consecutive tracks) and `ChannelRackPane` (load onto the hovered channel row, or append new channel(s) named from the file stem when dropped below existing rows).
  - **Internal `BrowserPane` drag-and-drop** into `PlaylistPane` and `ChannelRackPane`, preserving single-click Browser activation and reusing the same hit-test geometry and ghost preview as external drops.
  - **Context-aware `gf` Sample Picker in Playlist**: opening `gf` / `:pick` while the Playlist is focused targets `(playlistTrack, playlistTick)` with header chip `-> Playlist Trk N · Bar B`. `Enter` drops an Audio clip and closes, `Ctrl+Enter` drops and advances track while staying open, `Shift+Enter` drops on the next track and closes, and `Ctrl+o` / `:pick os` drops an OS-chosen audio file at the Playlist cursor.
- **Default `Master` routing, async decoding, and clip waveforms**:
  - **BREAKING (minor default change):** Dropped audio clips and `:clip audio` commands that omit `[ins]` default to `Master` (`0`) instead of `ins1`, matching FL Studio's unassigned audio clip default; explicit `[ins]` arguments continue to work identically.
  - Move `AddAudioClip` decoding off the UI thread via `SampleLoader` using an immediate placeholder clip (keeping `clipId` stable for `:stretch`, moves, and undo), computing 64-bin normalized waveform peaks and replacing the placeholder once decoded (or removing it and surfacing an error on failure).
  - Render 64-bin waveform peaks inside Playlist Audio clips instead of flat colored rectangles.
- **Mouse drag-to-move for existing Playlist clips**:
  - Drag any Pattern, Audio, or Automation clip across tracks and snapped ticks with grab-offset preservation and a ghost preview rectangle, dispatching undoable `cmd::MovePlaylistClip` on release. Pure clicks select without deleting.

## Capabilities

### New Capabilities

_(None — extends existing arrangement, workspace, and channel rack capabilities.)_

### Modified Capabilities

- `playlist-arrangement`: Async Audio clip decoding with placeholder resolution and `Master` (`0`) default routing, 64-bin waveform rendering inside Audio clips, mouse drag-to-move for Pattern/Audio/Automation clips with grab-offset preservation, and external/internal drag-and-drop audio import with multi-file track stacking.
- `vim-workspace`: Context-aware floating Sample Picker targeting Playlist `(playlistTrack, playlistTick)` when Playlist is focused (`Enter`/`Ctrl+Enter`/`Shift+Enter` and `Ctrl+o` / `:pick os`), plus internal Browser-to-Playlist and Browser-to-Channel-Rack drag-and-drop without breaking single-click activation.
- `channel-rack`: Drag-and-drop audio file import onto existing channel rows (async replace) and below the last row (creating new channel(s) named from the file stem up to channel capacity).

## Impact

- **Engine (`src/engine/`)**: `SampleLoader.h/.cpp` (reusable async Audio clip decode helper producing `SampleData` + `SamplePreviewInfo` 64-bin peaks).
- **Model (`src/model/`)**: `Playlist.h/.cpp` (waveform peaks field, pending decode flag, `moveClip`, pure C++20 `PlaylistGridGeometry` hit-test/snap helper), `ProjectCommand.h` (`MovePlaylistClip`, Playlist target fields on `OpenSamplePicker` / `OpenFileDialog`), `CommandParser.cpp` (`:clip audio` default `Master (0)`), `SamplePickerModel.h/.cpp` (`SamplePickerTargetKind` Channel vs. Playlist), `ModalInputRouter.cpp` (context-aware `gf` target), `ProjectState.h/.cpp` (async Audio clip placeholder + resolution/error cleanup, `MovePlaylistClip`, undo/redo).
- **UI (`src/ui/`)**: `WorkspaceComponent.h/.cpp` (`DragAndDropContainer`, Playlist-targeted picker/dialog routing, headless drop/drag helpers), `BrowserPane.h/.cpp` (drag initiation on `mouseDrag`), `PlaylistPane.h/.cpp` (`FileDragAndDropTarget`, `DragAndDropTarget`, ghost preview, waveform painting, clip drag-to-move), `ChannelRackPane.h/.cpp` (`FileDragAndDropTarget`, `DragAndDropTarget`, row/append drop ghost).
- **Tests (`tests/`)**: `test_playlist.cpp`, `test_sample_picker.cpp`, `test_engine_and_state.cpp`, `test_ui_smoke.cpp`, `test_phase3_model.cpp`, and pumping `ManualSampleExecutor` in `test_phase3_golden.cpp`, `test_phase3_soak.cpp`, and `test_plugin_sandbox.cpp` after `AddAudioClip`.
- **Docs**: Both `docs/wiki/` (`Playlist-and-Stretch.md`, `Modes-and-Keybindings.md`, `Ex-Commands-Reference.md`, `Home.md`) and task-based docs (`docs/index.md`, `docs/keywords.md`, `docs/workflows/arrange-a-song.md`, `docs/workflows/make-a-beat.md`, `docs/workflows/navigate-and-customize.md`), plus `README.md`.
- **Dependencies**: Zero new third-party dependencies (reuses JUCE `FileDragAndDropTarget`, `DragAndDropContainer`, `DragAndDropTarget`, and existing `SampleLoader`).
