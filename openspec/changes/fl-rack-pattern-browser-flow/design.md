# Design

## Context

See `proposal.md` for motivation and scope. On `HEAD` (`e6071ee`):
- `TransportBar` renders `patRect` (`Pat N`) as static text with no click, wheel, or menu handler, and `WorkspaceComponent`'s Fuzzy Palette `next_pattern` / `prev_pattern` actions call `SelectPattern{activePatternIndex() + 1}` which implicitly spawns new empty patterns.
- `ProjectState` stores `channels_` (active channel metadata + live `stepMask`/`pianoRoll`) and `patterns_` (up to 64 `PatternData` entries, each holding fixed `std::array<uint64_t, kMaxChannels> channelSteps` and `std::array<PianoRollClip, kMaxChannels> channelPianoRolls`), while `AudioEngine::numActiveChannels_` only grows monotonically (`std::max`) and `reapTrashQueue()` erases a `liveSamples_` entry unconditionally on `RetiredKind::SampleDataPtr`.
- `ChannelRackPane::mouseDown` opens a 3-item Fill menu on any right-click anywhere on a row, does not support drag-painting or right-drag erasing, has no label-click audition or insert-badge click/wheel hit-testing, and does not show sample stems or pitch badges.
- `BrowserPane` scans only flat regular files in a single directory, has no scrolling or directory/root navigation, and calls `activateItem` (which immediately dispatches `cmd::LoadSample`) on single-click `mouseUp`.
- `SamplePickerModel::open` always starts in `SamplePickerMode::Fuzzy` even with zero roots, `l` in Tree mode calls `activateRow` (loading & closing on files), and `SamplePickerOverlay` does not implement `mouseWheelMove`.
- `ModalInputRouter` routes `Enter` on a Channel Rack mini-preview row to `OpenChannelPianoRoll`, but allows `i`, `F`, and `gF` to edit hidden steps invisibly.

## Goals / Non-Goals

**Goals:**
- Deliver full FL Studio + Vim parity for Pattern switching, Channel lifecycle (Delete/Clone/Move), Channel Rack mouse & row-info ergonomics, Docked Browser audition/navigation/scrolling, `SamplePicker` polish, and mini-preview edit guards.
- Preserve strict real-time audio safety (zero heap allocations, zero locks, zero UAF on shared `SampleData*` or `IPluginNode*`) across channel deletion, cloning, and reordering during active playback.
- Keep all new logic behind deterministic pure C++20 seams (`BrowserModel`, `SamplePickerModel`, `ModalInputRouter`, `CommandParser`, `ProjectState`, `AudioEngine`) plus offscreen UI simulation seams (`ChannelRackPane`, `TransportBar`, `BrowserPane`, `SamplePickerOverlay`, `WorkspaceComponent`) testable with zero X11 windows.

**Non-Goals:**
- Drag-and-drop row reordering inside the Channel Rack (reordering is via `:movech` and the channel context menu's Move Up / Move Down in Pass 2).
- Multi-pattern Playlist clip drag-reassignment or pattern color customization.
- Changing the `.leeos` JSON project file schema version (existing channel/pattern/playlist serialization already round-trips deleted/cloned/moved channels cleanly).

## Architecture Overview

```mermaid
flowchart TD
    TB["TransportBar (patRect click/wheel/menu)"] -->|CyclePattern / CreateNewPattern / ClonePattern / DeletePattern| WC["WorkspaceComponent"]
    CR["ChannelRackPane (label, insert, drag steps, ctx menu)"] -->|Begin/CommitUndoTransaction + SetStep / Delete/Clone/MoveChannel| WC
    BR["BrowserPane + BrowserModel (pure C++20)"] -->|AuditionSample / LoadSample / dir nav| WC
    SP["SamplePickerOverlay + SamplePickerModel"] -->|wheel scroll / Tree default / l audition| WC
    MIR["ModalInputRouter (]p [p gn, mini-preview guard)"] -->|ProjectCommand| WC
    WC --> PS["ProjectState (cross-pattern channel ops, live pattern cycle, ref-safe TrashQ)"]
    PS -->|SPSC CmdQ: SetActiveChannelCount / SetChannelSample / SetChannelParams| AE["AudioEngine (RT-safe, zero alloc)"]
    AE -->|SPSC TrashQ: RetiredPtr| PS
```

## Decisions

### 1. Live Pattern Cycling & Workspace-Wide Bracket Prefix (`]p` / `[p` / `gn`)
- **Decision**: Add `cmd::CyclePattern{int delta = 1}` and `cmd::CreateNewPattern{std::string name}`. Promote `[` and `]` in `ModalInputRouter::handleNormal` to set `bracketPrefix_` across ALL panes (not just Piano Roll):
  - `]p` / `[p` emits `cmd::CyclePattern{+count}` / `cmd::CyclePattern{-count}` (cycles through live `!tombstone` patterns in `patterns_`, wrapping around; never implicitly spawns empty patterns).
  - `]c` / `[c` continues to switch channels in Piano Roll.
  - `]]` / `[[` nudges pan on `currentTarget()` across all panes.
  - `gn` (under `gPrefixPending_`) emits `cmd::CreateNewPattern{}` (allocates lowest tombstoned slot or appends up to `kMaxPatterns`).
- **Rationale**: In Pass 1, Piano Roll already promoted `[` / `]` to a prefix (`[c`/`]c` and `[[`/`]]`). Making `[` / `]` uniform across all panes eliminates pane-dependent muscle-memory surprises while giving global 2-keystroke pattern switching (`]p`/`[p`) and creation (`gn`).
- **Alternatives considered**: Making `]p` auto-create a new pattern at the end of the bank. Rejected because accidental `]p` presses would pollute the pattern bank with empty patterns; explicit `gn` + Transport Bar menu "New Pattern" is cleaner and matches FL Studio's F4 vs. `+`/`-` distinction.

### 2. Cross-Pattern Channel Delete, Clone, Move & RT-Safe Engine Contraction
- **Decision**:
  - Add undoable commands `cmd::DeleteChannel{int channelIndex, bool useFocusedChannel}`, `cmd::CloneChannel{int channelIndex, bool useFocusedChannel}`, and `cmd::MoveChannel{int fromIndex, int toIndex}` with Ex-commands `:delch [ch]`, `:clonech [ch]`, `:movech <from> <to>`.
  - Capture a `ProjectSnapshot` before mutation only after validating preconditions (so rejecting deletion of the last channel or cloning at `kMaxChannels` does not push a no-op undo entry).
  - Always `syncActivePatternFromChannels()` before mutating `channels_` and `patterns_`, apply the identical erase / insert-copy / rotate transformation across every pattern's `channelSteps` and `channelPianoRolls` in `patterns_`, and remap channel-targeted `AutomationClip`s (`autoTargetIsChannel == true`) in `playlist_`.
  - For `CloneChannel` on a channel hosting an instrument plugin: instantiate a fresh plugin via `pluginFactory_`, prepare it, and copy bypass + `saveStateBytes()` / `loadStateBytes()` so two channels never alias the same `IPluginNode*`.
  - Add `AudioCommandType::SetActiveChannelCount{intValue = newCount}` to `AudioTypes.h` / `AudioEngine.cpp`: when `newCount < numActiveChannels_`, deactivate slots `[newCount, numActiveChannels_)`, clear their `stepMask`, stop voices on those channels cleanly via `SamplerVoicePool::stopChannelVoices(ch)` (or fade-out ramp), and retire their `sample` / `instrumentPlugin` pointers via `trashQueue_`.
  - In `AudioEngine::processBlock` for `SetChannelSample`, only push `oldSample` to `trashQueue_` when `oldSample != newSample`. In `ProjectState::reapTrashQueue()` for `RetiredKind::SampleDataPtr`, check whether any active channel in `channels_` or any audio clip in `playlist_` still references `retired.ptr` before erasing from `liveSamples_` (matching `pruneUnusedRetiredPlugins()`).
- **Rationale**: Without `SetActiveChannelCount`, deleted trailing channels would keep sounding in `AudioEngine`. Without reference-checked `SampleDataPtr` reaping, cloning or reordering channels that share a `SampleData*` would free the sample while another channel is still reading it on the RT thread.
- **Alternatives considered**: Storing `std::vector` per pattern instead of `std::array<..., kMaxChannels>`. Rejected because `PatternData` already uses fixed-size `kMaxChannels` arrays throughout `ProjectSerializer` and `compilePlaylistPlan`; shifting/rotating the fixed array is O(32) and zero-allocation.

### 3. Channel Rack Separated Hit-Testing, Coalesced Drag Paint/Erase & Label Audition
- **Decision**:
  - Split each row in `ChannelRackPane` into explicit non-overlapping geometry helpers: `labelBounds(ch)`, `insertBadgeBounds(ch)`, `muteButtonBounds(ch)`, `soloButtonBounds(ch)`, `cutButtonBounds(ch)`, and `stepCellBounds(ch, step)` / `previewBounds(ch)`.
  - Step drag state machine in `ChannelRackPane`:
    - Left `mouseDown` on step `(ch, st)`: start drag with `dragMode_ = StepDragMode::Paint`, `dragPaintValue_ = !stepActive`, dispatch `BeginUndoTransaction{}`, then `SetStep{ch, st, dragPaintValue_}`, recording `lastDraggedStep_ = st`.
    - Right `mouseDown` on step `(ch, st)`: start drag with `dragMode_ = StepDragMode::Erase`, `dragPaintValue_ = false`, dispatch `BeginUndoTransaction{}`, then `SetStep{ch, st, false}`.
    - `mouseDrag`: map `event.x` to step index on `dragChannel_`; if valid and `!= lastDraggedStep_`, dispatch `SetStep{dragChannel_, st, dragPaintValue_}` (and interpolate across skipped steps during fast mouse drags so no gaps occur!).
    - `mouseUp`: dispatch `CommitUndoTransaction{}` and reset drag state.
  - Channel label left-click syncs focus to `(ChannelRack, ch)` and invokes an audition callback wired in `WorkspaceComponent` to `scheduleAuditionNote(ch, 60, 0.9f)` (reusing the exact 30 Hz auto-release `PendingAudition` timer already used by `PianoRollPane`).
  - Channel label right-click opens the full FL-style `juce::PopupMenu` (Open Piano Roll, Load Sample, Fill 2/4/8, Clear Steps, Rename, Clone, Move Up, Move Down, Delete), using an `onRequestRename(int ch)` callback to prefill `:rename <ch+1> `.
  - Insert badge (`M`/`I1..I16`) left-click cycles `+1`, right-click cycles `-1`, and `mouseWheelMove` over `insertBadgeBounds(ch)` cycles `+1`/`-1` without scrolling the rack.
  - Row info: `ChannelSnapshot` adds `sampleFileStem` (from `std::filesystem::path(ch.samplePath).stem()`) and `pitchSemitones`; render compact stem (when no instrument plugin is loaded and stem is non-empty) and signed pitch pill (`+2st` / `-5st`) when `pitchSemitones != 0`.
- **Rationale**: Matches FL Studio's #1 Channel Rack muscle memory (left-drag paint, right-drag erase, label audition, label context menu) while guaranteeing single-step undo per drag stroke via the existing `BeginUndoTransaction` / `CommitUndoTransaction` mechanism.

### 4. Pure C++20 `BrowserModel` & `SamplePicker` P2 Polish
- **Decision**:
  - Introduce `src/model/BrowserModel.h/.cpp` (zero JUCE dependency) owning `currentDir_`, `libraryRoots_`, `pluginItems_`, `items_` (`BrowserItem` with `isDirectory`, `isParentDir`, `isLibraryRoot`, `isPlugin`, `isInstrument`, `label`, `pathOrId`), `scrollOffset_`, and pure methods: `setDirectory`, `setLibraryRoots`, `setPluginItems`, `ascendToParent`, `activateIndex` (returns a structured `BrowserAction` — `None`, `AuditionAudio`, `LoadAudio`, `LoadInstrument`, `AppendFx`, `ChangedDirectory`), `auditionIndex`, `ensureVisible`, and `scrollBy`.
  - In `BrowserPane`:
    - `mouseUp` (without drag, single-click): audio items call `auditionIndex` (`cmd::AuditionSample{path}`); directories/roots/plugins only select on single-click.
    - `mouseDoubleClick` (and `Enter` when Browser is focused): calls `activateIndex` (loads audio/plugin or navigates directory/root).
    - `Space` when Browser is focused in `NORMAL` mode: auditions the selected audio item via `AuditionSample` (handled cleanly before global `TogglePlay` when `focusedPane_ == FocusedPane::Browser`).
    - `l` in Browser Normal mode: descends if selected item is a directory/root. `h` / `-` / `Backspace` in Browser Normal mode: ascends to parent directory.
    - `mouseWheelMove`: scrolls `scrollOffset_` via `BrowserModel::scrollBy`.
  - In `SamplePickerModel` & `SamplePickerOverlay`:
    - `SamplePickerModel::open` / `openForPlaylist`: if `roots.empty() && indexed.empty()`, set `mode_ = SamplePickerMode::Tree`; otherwise `SamplePickerMode::Fuzzy`.
    - In `SamplePickerModel::handleKey` (`SamplePickerMode::Tree`, `!treeFilterActive_`): on `key.ch == 'l'`, if selected row is a directory call `activateRow(selectedIndex_, false, false)`, else set `res.triggerAudition = !selectedAudioPath().empty()`.
    - Add `SamplePickerModel::scrollBy(int delta, int visibleRows)` and `SamplePickerOverlay::mouseWheelMove` (plus `simulateWheelScroll` test seam).
- **Rationale**: Extracting `BrowserModel` keeps filesystem scanning, root bookmarks, directory traversal, and scroll clamping 100% unit-testable without JUCE, matching `SamplePickerModel`'s proven architecture.

### 5. Channel Rack Mini-Preview `i` / `F` / `gF` Guard
- **Decision**: In `ModalInputRouter::handleNormal`, when `focusedPane_ == FocusedPane::ChannelRack` and `ctx.channelShowsPianoRollPreview && ctx.channelShowsPianoRollPreview(cursor_.channel)`:
  - Pressing `i` stays in `InputMode::Normal` and emits `cmd::ShowStatusMessage{"Row shows Piano Roll preview — press Enter for Piano Roll or gv for Step View", false}`.
  - Pressing `F` or `gF` emits `cmd::ShowStatusMessage{"Row shows Piano Roll preview — press gv for Step View before filling steps", false}` without mutating steps.
- **Rationale**: Prevents invisible step edits behind a Piano Roll mini-preview while keeping `gv` (Step View toggle) and `Enter` (open Piano Roll) discoverable in one glance.
- **Alternatives considered**: Silently auto-enabling `stepViewOverride_` on `i` / `F`. Rejected because changing the entire rack's view mode unexpectedly on a single keypress can disorient users who meant to edit the Piano Roll.

## Testability & Verification Plan

### Unit-Test Seams (Pure C++20, Zero JUCE GUI / Zero Audio Hardware)
- **`BrowserModel` tests**: directory listing (`../`, subdirs, supported audio extensions), `libraryRoots` quick-jump entries, `auditionIndex` vs. `activateIndex` separation, `ascendToParent`, and `scrollBy` / `ensureVisible` clamping on temporary test directories.
- **`SamplePickerModel` tests**: zero-root `open()` defaults to `Tree` mode; non-empty roots default to `Fuzzy`; Tree `l` on directory descends vs. `l` on audio file sets `triggerAudition = true` with `closeModal = false` and `command == nullopt`; `scrollBy` clamping.
- **`CommandParser` tests**: `:delch`, `:delch 2`, `:clonech`, `:clonech 3`, `:movech 1 3`, plus out-of-range/malformed error cases.
- **`ModalInputRouter` tests**: `]p`/`[p` across all panes (with counts), `gn`, `[[`/`]]` across all panes, Browser `h`/`l`/`-`/`Backspace`/`Space` routing, and mini-preview `i`/`F`/`gF` guard emitting `ShowStatusMessage` without entering `InsertStep` or emitting `FillChannelSteps`.
- **`ProjectState` & `AudioEngine` tests**:
  - `CyclePattern` skips tombstoned patterns and wraps cleanly; `CreateNewPattern` reuses lowest tombstoned slot.
  - `DeleteChannel` refuses last channel; `DeleteChannel` / `CloneChannel` / `MoveChannel` preserve `channelSteps`, `channelPianoRolls` across multiple patterns, and channel-targeted `AutomationClip`s; full `undo()` / `redo()` round-trip; cloned instrument plugin gets an independent `IPluginNode*` with copied state bytes.
  - `AudioEngine` channel contraction (`SetActiveChannelCount`) silences trailing slots and retires pointers via `TrashQ` with zero RT allocations; `reapTrashQueue()` retains shared `SampleData*` when another channel or Playlist clip still references it.

### Offscreen UI Smoke-Test Seams (Zero Real X11 Windows)
- `TransportBar`: `simulatePatternClick()`, `simulatePatternWheel(deltaY)` verifying live pattern cycling without creating patterns.
- `ChannelRackPane`: `simulateStepDragPaint(ch, startStep, endStep, isRightClick)` verifying coalesced single-undo stroke; `simulateLabelClick(ch)` verifying focus sync + audition note; `simulateInsertBadgeClick(ch, delta)` / `simulateInsertBadgeWheel(ch, deltaY)` verifying insert cycling without vertical scroll; offscreen `paint()` smoke test with sample stem + non-zero pitch badge.
- `BrowserPane`: `simulateRowSingleClick(row)` (auditions, does not overwrite channel), `simulateRowDoubleClick(row)` (loads or navigates), `simulateWheelScroll(deltaY)`.
- `SamplePickerOverlay`: `simulateWheelScroll(deltaY)` verifying scroll offset update.
- `WorkspaceComponent`: end-to-end keyboard (`]p`, `[p`, `gn`, `/` Fuzzy Palette pattern entries, `gb` + `Space`/`Enter`/`h`/`l`, `gf` zero-root Tree default, mini-preview `i`/`F` guard) and label-click audition auto-release via `simulateAuditionTicks`.

### Headless System Soak, Deterministic Regression & 4-Preset Sanitizer Matrix
- **Headless system soak & golden-render regression**: run deterministic offline audio stepping while cloning, reordering, and deleting channels (sharing samples and instrument plugins) mid-playback; verify finite stereo buffers (`!NaN`, `!Inf`) and deterministic golden-render parity before/after undo.
- **4-Preset Verification Matrix** (mandatory before completion):
  1. `debug` (full unit + integration + offscreen UI test suite)
  2. `asan-ubsan` (memory safety & UAF check on shared `SampleData*` / `IPluginNode*` across clone/move/delete + undo)
  3. `tsan` (concurrent SPSC `CmdQ` / `TrashQ` channel contraction and audition during playback)
  4. `rt-asan` (real-time allocator guard confirming zero heap allocations on the audio thread during `SetActiveChannelCount`, `SetChannelSample`, and `AuditionSample`)

## Risks / Trade-offs

- **[Risk] Changing bare `[` / `]` to a prefix operator across all panes changes pan-nudge from 1 key (`[`/`]`) to 2 keys (`[[`/`]]`)** → **Mitigation**: Piano Roll already shipped `[[`/`]]` in Pass 1; unifying all panes removes pane-specific inconsistency, and the statusline displays the pending `[`/`]` operator clearly. Update all docs and existing router tests accordingly.
- **[Risk] `Space` in focused Browser pane auditions instead of toggling transport** → **Mitigation**: Only intercept `Space` when `focusedPane_ == FocusedPane::Browser` and the selected item is an audio file; `Ctrl-Space` (pause/resume) and Transport Bar Play/Stop remain available, and switching focus back with `Ctrl-w l` immediately restores `Space` transport toggle.
- **[Risk] Reference-checked `SampleData*` reaping could retain unreferenced samples if a retired pointer is never re-checked** → **Mitigation**: Run a lightweight `pruneUnusedRetiredSamples()` pass whenever `reapTrashQueue()` drains a `SampleDataPtr` and after `DeleteChannel` / `restoreSnapshot`, bounded by `kMaxChannels` (32) and active Playlist clips.
