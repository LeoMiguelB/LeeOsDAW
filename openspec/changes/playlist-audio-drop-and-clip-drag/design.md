# Design

## Context

See [proposal.md](proposal.md) for motivation and user-facing scope. Existing codebase facts shaping this design:

- `SampleLoader` (`src/engine/SampleLoader.h/.cpp`) already supports `ISampleDecodeExecutor` (`ManualSampleExecutor` for tests) and `buildPreviewInfo(...)` computing 64 normalized waveform peak bins (`SamplePreviewInfo::waveformPeaks`).
- `PlaylistModel` (`src/model/Playlist.h/.cpp`) stores `PlaylistClip` values with stable monotonic IDs (`nextId_`). `PlaylistClip::targetInsert` currently defaults to `1` and `CommandParser.cpp` (`:clip audio`) defaults omitted `[ins]` to `1`.
- `ProjectState::applyCommand` (`cmd::AddAudioClip`) currently calls `loader_.decodeFileSync(...)` synchronously on the UI thread.
- `PlaylistPane::mouseDown` currently calls `simulateClipClick(...)` which emits `cmd::TogglePlaylistClip` (creating or deleting a Pattern clip). It does not yet hit-test existing clips for drag-to-move or accept file drops.
- `BrowserPane::mouseDown` currently activates the item immediately on press, which would conflict with starting a drag gesture; moving single-click activation to `mouseUp` (when drag has not started) keeps both workflows clean.
- `WorkspaceComponent` hosts `BrowserPane`, `ChannelRackPane`, `PlaylistPane`, `SamplePickerOverlay`, and `IFileDialogBackend` (`JuceFileDialogBackend` / `MockFileDialogBackend`).
- JUCE 8 `juce_gui_basics` already provides `juce::FileDragAndDropTarget`, `juce::DragAndDropContainer`, and `juce::DragAndDropTarget`.

## Goals / Non-Goals

**Goals:**
- Unify OS file drops, internal Browser drags, and Playlist-targeted `gf` / `:pick` / `Ctrl+o` around the existing `cmd::AddAudioClip` / `cmd::LoadSample` / `cmd::LoadSampleNewChannel` command pipeline.
- Default dropped/omitted Audio clips to `Master` (`0`) for FL Studio parity while keeping explicit `[ins]` routing intact.
- Keep all geometry mapping, drag-snap math, clip move logic, async decode queue resolution, and Playlist-targeted picker state in pure C++20 testable without X11 or audio hardware.
- Keep zero new third-party dependencies.

**Non-Goals:**
- Edge-drag clip resizing handles on Playlist clip borders (`<`/`>` and Visual resize already handle resizing; this pass focuses on clip body drag-to-move).
- Terminal file manager XDND (not possible from TTY apps; covered by `gf`, `Ctrl+v`, and `Ctrl+o`).
- Time-stretching UI handles or waveform zoom inside individual Playlist clips beyond 64-bin normalized preview peaks.
- Multi-clip drag-to-move selection group (single clip body drag is covered here; multi-clip relocation remains available via Visual yank/delete/paste).

## Architecture

```mermaid
flowchart LR
    subgraph Sources["Drop & Pick Entry Points"]
        OS["OS File Manager<br/>(XDND / OLE FileDragAndDropTarget)"]
        BR["BrowserPane<br/>(DragAndDropContainer)"]
        SP["SamplePickerOverlay<br/>(gf / :pick in Playlist)"]
        FD["IFileDialogBackend<br/>(Ctrl+o / :pick os)"]
    end

    subgraph Geometry["Pure C++20 Seams"]
        PG["PlaylistGridGeometry<br/>(pointToSlot, snapDraggedClipTick)"]
        SPM["SamplePickerModel<br/>(TargetKind: Channel | Playlist)"]
    end

    subgraph Model["Command & Async Decode"]
        PS["ProjectState<br/>(placeholder clip + MovePlaylistClip)"]
        SL["SampleLoader<br/>(ISampleDecodeExecutor + 64-bin peaks)"]
        PM["PlaylistModel<br/>(moveClip, waveformPeaks, pendingDecode)"]
    end

    subgraph Render["Audio & UI Output"]
        AE["AudioEngine<br/>(CompiledPlaylistPlan -> Master 0)"]
        PP["PlaylistPane<br/>(64-bin waveform + ghost preview)"]
        CR["ChannelRackPane<br/>(row load / append new ch)"]
    end

    OS --> PG
    BR --> PG
    OS --> CR
    BR --> CR
    SP --> SPM
    FD --> PS
    PG -->|"AddAudioClip / MovePlaylistClip"| PS
    SPM -->|"AddAudioClip (Master 0)"| PS
    PS -->|"placeholder clipId"| PM
    PS -->|"loadAudioClipAsync(clipId, path)"| SL
    SL -->|"SampleData + 64-bin peaks"| PS
    PS -->|"resolve clip + rebuild plan"| PM
    PM --> AE
    PM --> PP
```

## Decisions

1. **Default Audio clip routing to `Master` (`0`)**
   - *Decision*: Change `PlaylistClip::targetInsert` default, `cmd::AddAudioClip::targetInsert` default, and `CommandParser.cpp` (`:clip audio` when `[ins]` is omitted) from `1` to `kMasterNodeId` (`0`). Explicit `[ins]` arguments (`ins1..ins16` or `master`) keep working verbatim.
   - *Alternative considered*: Auto-routing `Trk N -> Ins N`. Rejected per user preference for FL Studio parity (unassigned audio clips go straight to Master).

2. **Async `AddAudioClip` with immediate placeholder clip**
   - *Decision*: When `cmd::AddAudioClip` runs, `ProjectState` immediately inserts a `PlaylistClip` (`kind = Audio`, `pendingDecode = true`, `durationTicks = kTicksPerBar`, `sample = nullptr`, `targetInsert = c.targetInsert`, `label = filename`), returns its stable `clipId`, and calls `loader_.loadAudioClipAsync(clipId, c.samplePath)`. Add `AudioClipLoadResult` (`clipId`, `path`, `data`, `waveformPeaks`, `durationSeconds`, `error`) and `drainCompletedAudioClips()` to `SampleLoader` reusing `ISampleDecodeExecutor`. On success, `ProjectState::pollSampleLoader()` fills `sample`, computes `durationTicks = max(240, round(sec * (bpm_ / 60.0) * kPpqn))`, copies `waveformPeaks`, clears `pendingDecode`, caches `sampleCacheByPath_`, stores `std::shared_ptr` in `liveSamples_`, and rebuilds `CompiledPlaylistPlan`. On failure, `pollSampleLoader()` removes the placeholder clip, sets `lastError_` / `lastStatusMessage_`, and logs an error.
   - *Alternative considered*: Blocking UI thread with `decodeFileSync`. Rejected because dropping large stems freezes the UI and audio control flow.
   - *Edge case (undo / immediate `:stretch`)*: Because the placeholder keeps the real `clipId`, `:stretch <clipId> ...` and `MovePlaylistClip` work even before decode finishes! Also if `sampleCacheByPath_` already contains `c.samplePath`, we can still populate waveform peaks and resolve cleanly immediately (zero duplicate disk reads) or compute peaks synchronously from the cached RAM buffer.
   - *Note for existing tests*: `test_phase3_golden.cpp`, `test_phase3_soak.cpp`, and `test_plugin_sandbox.cpp` use `ManualSampleExecutor` and call `AddAudioClip` / `:clip audio` followed immediately by rendering. Update those tests to call `pumpLoader()` + `state.pollSampleLoader()` right after `AddAudioClip` so golden renders match identically (`< 1e-6f`).

3. **Pure C++20 `PlaylistGridGeometry` seam**
   - *Decision*: Define `struct PlaylistGridGeometry` in `src/model/Playlist.h` (pure C++20, zero JUCE) with `x`, `y`, `width`, `height`, `visibleTracks = 8`, `visibleBars = 8`, plus `pointToSlot(px, py, snapTicks)` returning `std::optional<PlaylistSlot>{trackIndex, startTick}` and `snapDraggedClipTick(rawTick, grabOffsetTicks, snapTicks)`. Both `PlaylistPane` mouse/DnD handlers and unit tests call this exact helper.

4. **Non-destructive click vs. drag-to-move on `PlaylistPane`**
   - *Decision*: On `mouseDown`, check `playlist_.findClipAt(track, rawTick)`:
     - If an existing clip is hit: record drag state (`draggingClipId_`, `grabOffsetTicks_ = rawTick - clip->startTick`, `pressPos_`, `dragMoved_ = false`) and sync focus/cursor to that clip without deleting it.
     - On `mouseDrag`: once pointer movement exceeds `4 px`, set `dragMoved_ = true`, compute preview `(previewTrack, previewTick)` via `PlaylistGridGeometry`, and repaint the translucent ghost outline.
     - On `mouseUp`: if `draggingClipId_ != 0 && dragMoved_` and `(previewTrack != origTrack || previewTick != origTick)`, dispatch undoable `cmd::MovePlaylistClip{draggingClipId_, previewTrack, previewTick}`; else leave the clip untouched.
     - On empty space click (no clip hit): dispatch `cmd::TogglePlaylistClip` on click (matching existing quick-place behavior!).
   - *Alternative considered*: Keeping `TogglePlaylistClip` deletion on mouse click. Rejected because FL users expect clicking a clip to select/grab it, while `x` or right-click deletes.

5. **Shared internal drag payload string**
   - *Decision*: `BrowserPane` calls `DragAndDropContainer::findParentDragContainerFor(this)->startDragging("leeos_audio:" + item.pathOrId, this)` once drag exceeds `4 px` (moving single-click `activateItem` to `mouseUp` when `!didDrag_`). Both `PlaylistPane` and `ChannelRackPane` implement `isInterestedInDragSource` checking the `"leeos_audio:"` prefix (and supported audio extension) plus `FileDragAndDropTarget::isInterestedInFileDrag` checking extensions via existing `isSupportedAudioExtension(...)`.

6. **Context-aware `SamplePickerModel` target**
   - *Decision*: Add `enum class SamplePickerTargetKind : uint8_t { Channel, Playlist };` and `SamplePickerTarget { SamplePickerTargetKind kind; int channel; int playlistTrack; int64_t playlistTick; };` to `SamplePickerModel`. When `gf` / `:pick` opens with `focusedPane() == FocusedPane::Playlist`, `SamplePickerModel` sets `Playlist` target:
     - Header chip renders `-> Playlist Trk N · Bar B`.
     - Action legend updates to `Enter: Drop clip & close`, `Ctrl-Enter: Drop & next track (stay open)`, `Shift-Enter: Drop on next track & close`.
     - `Enter` emits `cmd::AddAudioClip{track, tick, path, kMasterNodeId}` and closes; `Ctrl+Enter` emits `AddAudioClip`, increments `playlistTrack` (clamped `0..kMaxPlaylistTracks-1`), and stays open; `Shift+Enter` emits `AddAudioClip` on `std::min(track + 1, kMaxPlaylistTracks - 1)` and closes.
     - `Ctrl+o` / `:pick os` routes the OS-chosen file through `AddAudioClip` at `(playlistTrack, playlistTick, kMasterNodeId)`.

7. **64-bin waveform storage on `PlaylistClip`**
   - *Decision*: Add `std::array<float, SamplePreviewInfo::kWaveformBins> waveformPeaks{};`, `bool hasWaveformPeaks = false;`, and `bool pendingDecode = false;` to `PlaylistClip`. When loading a `.leeos` project (in `ProjectState::restoreSnapshot`), recompute `waveformPeaks` using `SampleLoader::buildPreviewInfo` for restored Audio clips so saved songs also show waveforms immediately.

## Testability Seams & Verification Strategy

- **Unit tests (headless, no X11, no audio hardware)**:
  - `tests/test_playlist.cpp`: `PlaylistGridGeometry::pointToSlot` / `snapDraggedClipTick` (bounds, snapping, grab offset), `PlaylistModel::moveClip` (valid move, track/tick clamping, invalid ID), `PlaylistClip::targetInsert` default `0` (`Master`).
  - `tests/test_sample_picker.cpp`: `SamplePickerModel` Playlist target (`Enter`, `Ctrl+Enter` advancing track + staying open, `Shift+Enter` next track + closing).
  - `tests/test_phase3_model.cpp`: `:clip audio` omitting `[ins]` defaults to `0` (`Master`); explicit `ins3` still sets `3`.
- **Integration tests**:
  - `tests/test_engine_and_state.cpp`: async `AddAudioClip` placeholder creation, `clipId` stability, `ManualSampleExecutor` resolution populating `waveformPeaks` & `durationTicks`, cached-path fast path, decode failure removing placeholder & setting error, undoable `MovePlaylistClip`, and `ChannelRack` multi-file drop helper.
- **UI smoke tests (offscreen `1280x720`, zero real X11 windows)**:
  - `tests/test_ui_smoke.cpp`: `simulatePlaylistFileDrop` (multi-file stacking + `.txt` ignored + ghost preview paint), `simulateChannelRackFileDrop` (replace row + append below last row from file stem), `simulatePlaylistClipDrag` (drag moves clip, pure click preserves clip), `gf` from focused Playlist with `MockFileDialogBackend` (`Ctrl+o` drops Audio clip to `Master`, cancel leaves clips intact), offscreen waveform paint on resolved Audio clip.
- **Regression, soak, and sanitizer matrix**:
  - Update `tests/test_phase3_golden.cpp`, `tests/test_phase3_soak.cpp`, and `tests/test_plugin_sandbox.cpp` to pump loader after `AddAudioClip`.
  - Run all 4 CMake presets (`default`, `radsan`, `asan-ubsan`, `tsan`), verifying Phase 1–3 golden null tests remain `< 1e-6f`, soak tests pass, and zero RT violations, data races, leaks, or UB occur in new code.

## Risks / Trade-offs

- **Existing tests expecting `AddAudioClip` to be synchronous** → Only `test_phase3_golden.cpp`, `test_phase3_soak.cpp`, and `test_plugin_sandbox.cpp` invoke `AddAudioClip` directly; updating them to pump loader keeps async runtime behavior clean and preserves golden determinism.
- **Linux terminal FEs (`yazi`/`lf`) cannot emit X11 XDND drops** → Documented honestly; users on terminal FEs use context-aware `gf`, `Ctrl+v` paste, or `Ctrl+o` OS dialog.
- **Browser `mouseDown` vs. `mouseDrag` conflict** → Moving single-click activation to `mouseUp` when `!didDrag_` guarantees dragging a sample never accidentally overwrites the focused Channel Rack channel.
- **Default `:clip audio` routing change (`ins1` -> `Master`)** → Existing golden/soak tests pass explicit `ins2`, so zero golden renders change; users omitting `[ins]` get FL-parity `Master` routing.
