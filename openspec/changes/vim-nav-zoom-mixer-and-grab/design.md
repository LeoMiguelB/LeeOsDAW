# Design: Vim Navigation, Zoom, Mixer Ergonomics & Playlist Grab

## Context

See `proposal.md` for motivation and scope. LeeOsDAW maintains a strict separation between:
- **Pure C++20 Model & Input Layer (`src/model/`)**: `ModalInputRouter`, `ProjectState`, `PlaylistModel` / `PlaylistViewport`, `PianoRollClip` / `PianoRollViewport`, `SamplePickerModel`, and `ProjectCommand` — all zero-JUCE and directly unit-testable without a display server or audio device.
- **JUCE UI Layer (`src/ui/`)**: `WorkspaceComponent`, `PlaylistPane`, `PianoRollPane`, `ChannelRackPane`, `BrowserPane`, `MixerPane`, `StatuslineBar`, `Theme.h` — thin view/dispatch layers over model state, testable via offscreen JUCE component tests without spawning X11 windows.
- **Real-Time Audio Engine (`src/engine/`)**: Lock-free, allocation-free audio callback consuming immutable compiled plans published atomically by `ProjectState`.

All six items in this change live strictly in the model and UI layers; the audio callback remains untouched and retains zero heap allocations and zero locks.

## Goals / Non-Goals

**Goals:**
- Keep 100% of new state-machine logic (snap re-snapping, zoom math, coarse jump arithmetic, Mixer count & shortcut routing, and `PlaylistGrab` lifecycle) inside pure C++20 model classes with deterministic unit tests.
- Ensure `PlaylistGrab` commits as a single atomic undo entry on `Enter` and rolls back completely on `Esc` without mutating either the undo stack or redo stack.
- Maintain strict keyboard/mouse parity across Playlist right-edge drag, fine-snap zooming, and Mixer level/pan controls.
- Eliminate the Mixer bare-digit count-interception bug and clean up duplicate request-consumer calls in `WorkspaceComponent.cpp`.

**Non-Goals:**
- Modifying audio-thread DSP, stretcher algorithms, or plugin sandbox IPC.
- Changing `:fit <bars>` semantics (kept intact).
- Adding floating windows or breaking the single-window tiled workspace.

## Architecture & State Flow

```mermaid
stateDiagram-v2
    [*] --> Normal
    Normal --> Visual : v
    Visual --> Normal : Esc / y / d / x
    Normal --> PlaylistGrab : t (StretchEnd) / r (ResizeEnd) / M (Move)
    PlaylistGrab --> PlaylistGrab : motions (h/l/H/L/w/b/e/W/B/0/^/$/j/k/gg/G), gs, T (flip Trim/Stretch)
    PlaylistGrab --> Normal : Enter (CommitUndoTransaction)
    PlaylistGrab --> Normal : Esc (CancelUndoTransaction + restore cursor)
```

```mermaid
flowchart LR
    Key["KeyInput (UI / Headless Test)"] --> Router["ModalInputRouter (pure C++20)"]
    Router -->|ProjectCommand| Dispatch["WorkspaceComponent::dispatchCommand"]
    Dispatch -->|ViewportZoom| Viewports["PlaylistViewport / PianoRollViewport"]
    Dispatch -->|SetGridSnap| State["ProjectState::applyCommand"]
    Dispatch -->|SetGridSnap| Resnap["ModalInputRouter::resnapCursorToGrid"]
    Dispatch -->|SlicePlaylistClip| SliceSeek["PlaylistModel::sliceClipAt + stopped-only SetPlayheadTick"]
    Dispatch -->|Begin/Commit/CancelUndoTransaction| Undo["ProjectState transaction & UndoStack"]
    State -->|atomic plan swap| Engine["AudioEngine (RT-safe, untouched)"]
```

## Decisions

### 1. Snap-Change Cursor Re-Snapping (`GridSnap` -> `ModalInputRouter`)
- **Decision**: Add a pure helper `int64_t snapTickToNearest(int64_t tick, GridSnap snap) noexcept` (returning `tick` unchanged when `snap == GridSnap::None`, else `((tick + S/2) / S) * S` where `S = gridSnapTicks(snap)`) and `ModalInputRouter::resnapCursorToGrid(FocusedPane pane, GridSnap newSnap, const GridContext& ctx) noexcept`.
- **Wiring**: After `ProjectState::applyCommand(cmd::SetGridSnap)` updates `playlistSnap_` or `pianoRollSnap_`, `WorkspaceComponent::dispatchCommand` invokes `router_.resnapCursorToGrid(...)` with the updated `GridContext` (which clamps bounds and syncs `visual_.endPlaylistTick` / `visual_.endTick` if `visual_.active`).
- **Alternative Considered**: Performing re-snap inside `ModalInputRouter::handleKey` before `ProjectState` applies `SetGridSnap`. Rejected because `:snap <div|none>` enters via `CommandParser`, and `gs` cycles `ProjectState`'s stored snap value; re-snapping immediately after `ProjectState::applyCommand(cmd::SetGridSnap)` guarantees identical behavior for both `gs` and `:snap` in Normal, Visual, and `PlaylistGrab` modes.

### 2. Universal Keyboard Zoom & Fine-Snap Playlist Grid
- **Decision**:
  - Introduce `enum class ViewportZoomAction : uint8_t { ZoomIn, ZoomOut, Reset, Fit, CenterOnCursor }` and non-undoable `cmd::ViewportZoom { FocusedPane pane; ViewportZoomAction action; int count = 1; }`.
  - Add `zPrefixPending_` to `ModalInputRouter` (shown as `"z"` in `pendingOperatorString()`), handling `zi`, `zo`, `z0`, `zf`, `zz` in both Normal and Visual modes.
  - Handle `Ctrl-=` / `Ctrl-+` (`ZoomIn`), `Ctrl--` (`ZoomOut`), and `Ctrl-0` (`Reset`) in `ModalInputRouter` (and ensure `WorkspaceComponent::keyPressed` preserves `ch = '=' | '+' | '-' | '0'` when `ctrl` is held).
  - Extend `PlaylistViewport::kZoomBarLevels` to `std::array<int, 6>{1, 2, 4, 8, 16, 32}` (default `visibleBars = 8`), and add pure viewport methods:
    - `PlaylistViewport::resetZoom()`, `fitRange(int64_t songEndTick)`, `centerOnCursor(int track, int64_t tick)`.
    - `PianoRollViewport::resetZoom(int64_t patternTotalTicks)`, `fitRange(int64_t patternTotalTicks)`, `centerOnCursor(int midiNote, int64_t tick, int64_t patternTotalTicks)`.
  - In `PlaylistPane::paint`, compute the sub-bar grid step dynamically: start from `playlistSnapTicks_` (or `kTicksPerSixteenth` / `120` when `snap == None` and zoomed to 1–2 bars) and double/coarsen until `lineStep * pxPerTick >= 6.0f` so fine snaps (`1/32` and `none`) render crisp sub-bar lines when zoomed in without saturating into a solid fill when zoomed out.
  - Replace the hardcoded `240`-tick minimum duration floor in `PlaylistPane` right-edge drag, `PlaylistModel::resizeClipAt`, `PlaylistModel::stretchAudioClipToDuration`, `PlaylistModel::addClip`, and `cmd::ResizeOrStretchPlaylistClipById` with `kNoneSnapMicroStepTicks` (`15` ticks) or `std::max<int64_t>(kNoneSnapMicroStepTicks, snap)` during snapped drags, so `1/32` (`120` ticks) and `none` (`15`-tick micro-steps) work accurately.
- **Alternative Considered**: Handling zoom keys directly in `WorkspaceComponent::keyPressed` bypassing `ModalInputRouter`. Rejected because routing through `ModalInputRouter` keeps `showcmd` (`z`), count consumption, Visual-mode parity, and headless router unit testing unified.

### 3. Stopped-Only Playhead Seek on `S` (`SlicePlaylistClip`)
- **Decision**: In `ProjectState::applyCommand(cmd::SlicePlaylistClip)`: when `playlist_.sliceClipAt(c.trackIndex, c.sliceTick, bpm_, engine_.sampleRate())` returns `true`, call `rebuildAndPushPlaylistPlan()`, and if `!isPlaying_`, seek the engine playhead to `c.sliceTick` (`engine_.setPlayheadTick(c.sliceTick)`). When `isPlaying_` is `true`, do not seek.
- **Alternative Considered**: Emitting a separate `SetPlayheadTick` command from `ModalInputRouter`. Rejected because `ModalInputRouter` does not know whether the slice succeeded (cursor might be on empty space or a clip edge) nor whether transport is currently playing. `ProjectState` owns both facts atomically.

### 4. Coarse / Mid-Tier Jumps (`H`/`L`, `Ctrl-d`/`Ctrl-u`) & Visual `g`-Prefix
- **Decision**:
  - Extend `GridContext` with optional viewport row counts (`int browserVisibleRows = 16; int channelRackVisibleRows = 16;`) populated by `WorkspaceComponent::makeGridContext()` from `BrowserPane` and `ChannelRackPane` so half-page jumps (`std::max(1, visibleRows / 2)`) remain pure and deterministic in unit tests.
  - **`H` / `L`** (Normal & Visual, counted):
    - Playlist: `±count * kTicksPerBar` (`3840` ticks)
    - Piano Roll: `±count * kPpqn` (`960` ticks, 1 beat)
    - Channel Rack: `±count * 16` steps (1 bar)
  - **`Ctrl-d` / `Ctrl-u`** (Normal & Visual, counted):
    - Piano Roll: `±count * 12` semitones (`Ctrl-u` up, `Ctrl-d` down)
    - Browser: `±count * std::max(1, ctx.browserVisibleRows / 2)`
    - Channel Rack: `±count * std::max(1, ctx.channelRackVisibleRows / 2)` (clamped to `[0, numChannels - 1]`, smoothly navigating up to 32 channels)
    - Mixer: `cmd::NudgeFaderDb{currentTarget(), (Ctrl-u ? +6.0f : -6.0f) * count}`
  - **Sample Picker (`SamplePickerModel::handleKey`)**:
    - Accept `int visibleRows` (or store `lastVisibleRows_` updated by `ensureVisible` / default `14`) so `Ctrl-d` / `Ctrl-u` jumps `±std::max(1, visibleRows / 2)` rows in **both** `SamplePickerMode::Fuzzy` and `SamplePickerMode::Tree`.
    - Because `Ctrl-u` previously cleared `fuzzyQuery_` / `treeFilter_` in `SamplePickerModel`, rebind query-clear to `Ctrl-x` (or `Ctrl-l`) while keeping `Ctrl-w` (delete previous word) and `Backspace` intact, and update any existing SamplePicker unit test that asserted `Ctrl-u` cleared the query.
  - **Visual `g`-prefix**: Add `gPrefixPending_` handling in `handleVisual` supporting `gs` (emit `cmd::SetGridSnap{..., cycle=true}`) and `gg` (jump to top of focused pane and sync `visual_.end*`).

### 5. Mixer Count Bugfix (`g1`–`g8`) & Extreme Level Shortcuts
- **Decision**:
  - Remove the bare `1`–`8` early-return intercept in `ModalInputRouter::handleNormal` for `FocusedPane::Mixer` so all digits `1`–`9` (and trailing `0`) accumulate into `pendingCount_` identically to every other pane.
  - Inside `gPrefixPending_` when `focusedPane_ == FocusedPane::Mixer`, handle `'1'..'8'` to set `cursor_.fxSlot = key.ch - '1'` and emit `cmd::MoveCursor`.
  - Add Mixer Normal-mode bindings:
    - `Ctrl-d` / `Ctrl-u`: `NudgeFaderDb` by `±6.0f * count`
    - `r`: `SetFaderDb{currentTarget(), 0.0f}`
    - `M`: `SetFaderDb{currentTarget(), -60.0f}` (`-inf`, matching `dbToLinear(-60.0f) == 0.0f`)
    - `<` / `>`: `NudgePan{currentTarget(), (±0.25f) * count}`
    - `C`: `SetPan{currentTarget(), 0.0f}`

### 6. Interactive Vim Playlist Grab (`InputMode::PlaylistGrab`)
- **Decision**:
  - Add `InputMode::PlaylistGrab` (`inputModeName` -> `"GRAB"`, `theme::kModeGrab` amber/orange highlight) and `enum class GrabKind : uint8_t { Move, ResizeEnd, StretchEnd }`.
  - Add a lightweight `struct PlaylistGrabTarget { uint32_t clipId = 0; PlaylistClipKind kind = PlaylistClipKind::Pattern; int trackIndex = 0; int64_t startTick = 0; int64_t durationTicks = kTicksPerBar; float stretchRatio = 1.0f; };` and `std::function<std::optional<PlaylistGrabTarget>(int track, int64_t tick)> findPlaylistClipAt` to `GridContext`.
  - Add non-undoable `cmd::CancelUndoTransaction{}` to `ProjectCommand`. In `ProjectState::cancelUndoTransaction()` (or a `rollbackUndoTransaction()` invoked by `cmd::CancelUndoTransaction`), if `inUndoTransaction_` is active and `pendingTransactionSnapshot_` is present, restore `pendingTransactionSnapshot_` via `restoreSnapshot(*snap)` when `transactionMutated_` is true, then clear transaction state **without** pushing to `undoStack_` and **without** clearing `undoStack_`'s redo history. Also relax `ProjectState::applyCommand`'s transaction command-type check while inside a grab (or allow `MovePlaylistClip` / `ResizeOrStretchPlaylistClipById` within the same transaction without premature split-commit) so flipping `T` (Trim <-> Stretch) mid-grab remains 1 atomic undo step!
  - Entry keys in Playlist Normal mode:
    - `t`: requires Audio clip at cursor -> enters `PlaylistGrab` with `GrabKind::StretchEnd`, positions cursor at clip right edge (`startTick + durationTicks`), emits `cmd::BeginUndoTransaction{}`.
    - `r`: requires any clip at cursor -> enters `PlaylistGrab` with `GrabKind::ResizeEnd`, positions cursor at clip right edge, emits `cmd::BeginUndoTransaction{}`.
    - `M`: requires any clip at cursor -> enters `PlaylistGrab` with `GrabKind::Move`, emits `cmd::BeginUndoTransaction{}`.
  - Inside `handlePlaylistGrab`:
    - `Enter`: emits `cmd::CommitUndoTransaction{}`, clears grab state, returns to `InputMode::Normal`.
    - `Esc` (handled in `handleKey` before switch): restores pre-grab `cursor_`, clears grab state, emits `cmd::CancelUndoTransaction{}`, returns to `InputMode::Normal`.
    - `T` (when `grabKind_ != GrabKind::Move` and clip is Audio): toggles `ResizeEnd` <-> `StretchEnd` live and re-applies the current target duration using the new mode.
    - `g` -> `gs`: cycles Playlist snap mid-grab without leaving `PlaylistGrab`; `gg` (in `Move` mode): jumps target track to Track 1.
    - Motions (`h`/`l`, `H`/`L`, `w`/`b`/`e`, `W`/`B`, `0`/`^`/`$`, plus `j`/`k`/`G` in `Move` mode, all counted): update grab target track/tick/end-tick, clamp duration to `>= kNoneSnapMicroStepTicks`, emit `cmd::MovePlaylistClip` or `cmd::ResizeOrStretchPlaylistClipById`, and update `router_.grabStatusText()` (e.g., `"[GRAB STRETCH 1.25x · 2.0b]"`, `"[GRAB RESIZE 2.0b]"`, `"[GRAB MOVE Trk 2 · Bar 3]"`).
  - Statusline displays `GRAB` badge and `router_.grabStatusText()` prominently while in `InputMode::PlaylistGrab`.

## Testability Seams & Verification Strategy

- **Unit Test Seams (Pure C++20, Zero JUCE / Zero Audio Hardware)**:
  - `ModalInputRouter` + synthetic `GridContext`: tests snap re-snapping (all 9 `GridSnap` values + Visual sync), `z`-prefix & `Ctrl-=/+/- /0` zoom emission + `showcmd`, `H`/`L` & `Ctrl-d`/`Ctrl-u` across all 5 panes in Normal & Visual, Visual `g`-prefix (`gs`, `gg`), Mixer count accumulation (`20j`, `12k`, `20]]`) + `g1`–`g8` + `r`/`M`/`<`/`>`/`C`, and full `PlaylistGrab` state machine (`t`/`r`/`M`, live motions, `T` toggle, `gs` mid-grab, `Enter` commit, `Esc` rollback).
  - `PlaylistViewport` & `PianoRollViewport`: tests `{1, 2, 4, 8, 16, 32}` bar zoom steps, `resetZoom()`, `fitRange()`, `centerOnCursor()`, and bounds clamping.
  - `SamplePickerModel`: tests `Ctrl-d` / `Ctrl-u` half-page scrolling in both Fuzzy and Tree modes.
  - `ProjectState` + headless `AudioEngine`: tests stopped-only playhead seek on `S` slice (verifying seek when stopped, no-seek when playing), fine-snap `1/32` & `none` clip resize/stretch below `240` ticks, and `BeginUndoTransaction` -> multiple grab mutations -> `CommitUndoTransaction` (1 undo step) vs `CancelUndoTransaction` (exact restore, undo/redo depths unchanged).
- **Integration / Offscreen UI Smoke Tests (Headless JUCE, Zero X11 Windows)**:
  - `WorkspaceComponent` offscreen smoke tests: `KeyInput` dispatch for `zi`/`zo`/`z0`/`zf`/`zz`, `Ctrl-=`/`Ctrl--`/`Ctrl-0`, `gs` cursor re-snap, `S` slice seek, `PlaylistGrab` full lifecycle with `StatuslineBar` `GRAB` badge & readout verification, `PlaylistPane` fine-snap right-edge drag & paint smoke test at `1`-bar zoom.
- **Sanitizer & Regression Matrix**:
  - Run full CTest suite across all 4 CMake presets: `default`, `asan-ubsan`, `tsan`, and `release` (verifying zero ASan/UBSan/TSan findings and zero RT-safety regressions).

## Risks / Trade-offs

- **Risk: `Ctrl-u` reassignment in `SamplePickerModel` conflicts with existing query-clear habit/tests** → Mitigation: Rebind query-clear to `Ctrl-x` (keeping `Ctrl-w` word-delete and `Backspace`), update existing `SamplePickerModel` unit tests, and document the change clearly in both `docs/wiki/` and `docs/`.
- **Risk: Mixer bare `1`–`8` relocation to `g1`–`g8` breaks muscle memory or existing tests** → Mitigation: Update all existing Mixer FX slot tests to `g1`–`g8`, document the **BREAKING** keybinding change in `proposal.md`, wiki, and task docs, and verify `20j`/`12k`/`20]]` counts work reliably.
- **Risk: `ProjectState::applyCommand` splits an active undo transaction when `T` flips `ResizeOrStretchPlaylistClipById` vs other commands or if `CancelUndoTransaction` leaves stale audio plans** → Mitigation: Keep `ResizeOrStretchPlaylistClipById` as a single command type for both trim and stretch (differentiated by `bool stretch`), and have `CancelUndoTransaction` invoke `restoreSnapshot()` which already rebuilds and pushes all engine plans cleanly.
- **Risk: Sub-bar grid lines at `1/32` or `none` turn into a solid wall when zoomed out to 16–32 bars** → Mitigation: Enforce a minimum pixel spacing threshold (`>= 6.0f` px) in `PlaylistPane::paint` so fine grid lines appear only when legible.
