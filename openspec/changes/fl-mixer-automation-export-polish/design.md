# Design

## Context

This design implements Pass 3 (`fl-mixer-automation-export-polish`) of the FL Studio + Vim UX audit on top of the current `HEAD` (`ac08122`) architecture. See [proposal.md](proposal.md) for motivation and scope, and the delta specifications under `specs/` for behavioral contracts.

Core architectural invariants preserved throughout:
- **Single-source command pipeline**: every keyboard motion, Ex-command, and mouse click/drag dispatches typed `ProjectCommand` variants into `ProjectState::applyCommand(...)`, ensuring undo/redo, persistence, and audio-engine synchronization remain identical across input paths.
- **Zero audio-thread heap allocations or locks**: `AudioEngine::processBlock` continues to read only pre-allocated atomic controls and lock-free swapped `CompiledAudioPlan`, `CompiledNoteSchedule`, and `CompiledPlaylistPlan` snapshots.
- **Testability-first pure C++20 seams**: all geometry, coordinate mapping, command parsing, history state, and edge-removal logic live in hardware- and GUI-independent `src/model/` code; all OS file dialogs route through the injectable `IFileDialogBackend` interface; all UI interactions expose `simulate*` parity helpers tested offscreen in `tests/test_ui_smoke.cpp` with zero real X11 windows.

```mermaid
flowchart LR
    UI["UI Panes (Playlist, Mixer, PianoRoll, TransportBar)"] -->|"ProjectCommand"| PS["ProjectState"]
    VIM["ModalInputRouter + CommandParser"] -->|"ProjectCommand"| PS
    PS -->|"Atomic Swap (Off-RT)"| ENG["AudioEngine (RT Callback)"]
    PS -->|"FileDialogRequest"| WS["WorkspaceComponent"]
    WS -->|"Async Non-Blocking"| FDB["IFileDialogBackend (JUCE / Mock)"]
    FDB -->|"Callback -> ProjectCommand"| WS
```

## Goals / Non-Goals

**Goals:**
- Make Playlist Audio clips self-describing (`#id`, routing, gain, stretch) and editable by cursor or explicit ID via commands and context menu.
- Provide full visual and interactive Automation clip breakpoint editing in `PlaylistPane` plus one-click creation from `MixerPane`.
- Complete `MixerPane` FL-style direct manipulation (pan drag, `Alt+click`/double-click resets, arm/routing/send/sidechain badges, `:rmsend`, horizontal scrolling).
- Provide persistent `REC` toggle + armed badge in `TransportBar` and non-blocking native OS Save/Open dialogs for `:w`, `:e`, and `:export`.
- Add Piano Roll Ghost Notes (`gG` / `:ghost`), bottom Velocity Stalk Lane, and CommandBar `Up`/`Down` history.

**Non-Goals:**
- Curved/Bézier or tension handles on automation segments (piecewise-linear breakpoints only in Pass 3; `AutomationPoint` stays schema-v2 compatible).
- Editing ghost notes directly from another channel or multi-channel Piano Roll selection.
- Multi-bar audio recording punch-in/punch-out regions or multi-stem track export.
- Rebinding `<`/`>` in Playlist (they remain clip resize operators).

## Decisions

### 1. Audio Clip Readout, Cursor-Targeted `:stretch`, `:cliproute`, & `:clipgain`

- **Command structs (`src/model/ProjectCommand.h`)**:
  - Extend `cmd::SetClipStretch` with `bool useCursorClip = false;` (default `false` preserves all existing call sites).
  - Add `cmd::SetClipRoute{uint32_t clipId = 0; int targetInsert = kMasterNodeId; bool useCursorClip = false;}`.
  - Add `cmd::SetClipGain{uint32_t clipId = 0; float gainDb = 0.0f; bool useCursorClip = false;}`.
  - All three are undoable in `ProjectState::isUndoableCommand` and trigger `rebuildAndPushPlaylistPlan()`.
- **Cursor resolution in `ProjectState`**:
  - `ProjectState` already tracks `focusedCursor_` (updated via `setFocusedCursorForReload(router_.cursor())` — we can keep/alias this cursor sync on every command/mouse focus sync). When `useCursorClip == true`, `ProjectState` resolves `playlist_.findClipAt(focusedCursor_.playlistTrack, focusedCursor_.playlistTick)` and verifies `clip->kind == PlaylistClipKind::Audio`. If none is found, it sets `lastError_` / `lastStatusMessage_` to `"No Audio clip under Playlist cursor"` without mutating state.
- **Parser (`src/model/CommandParser.cpp`)**:
  - `:stretch <on|off> [ratio] [semi] [origBpm]` when `tokens[1]` is `"on"` or `"off"` emits `SetClipStretch{0, enabled, ratio, semi, origBpm, /*useCursorClip=*/true}`; when `tokens[1]` parses as an integer `>= 1`, it parses the existing `<clipId> <on|off> ...` form (`useCursorClip = false`).
  - `:cliproute [clipId] <master|ins1..ins16>`: 2 tokens (`:cliproute ins5`) sets `useCursorClip = true`; 3 tokens (`:cliproute 4 ins5`) sets `clipId = 4, useCursorClip = false`.
  - `:clipgain [clipId] <-60..+12>`: 2 tokens (`:clipgain -3.5`) sets `useCursorClip = true`; 3 tokens (`:clipgain 4 -3.5`) sets `clipId = 4, useCursorClip = false`. Gain range `[-60.0, +12.0]` dB allows modest clip gain boost as well as attenuation.
- **UI readout & context menu (`src/ui/PlaylistPane.cpp`)**:
  - Pure helper `formatAudioClipBadge(const PlaylistClip&)` formats `#<id> [M]` or `#<id> [I<n>]` for the clip label and header metadata (`#<id> | I5 | -3.5 dB | ST 1.25x +2st`).
  - Right-clicking an Audio clip in `PlaylistPane` opens a `juce::PopupMenu` with Route submenu (`Master`, `Insert 1..16`), Gain presets (`+6 dB`, `+3 dB`, `0 dB (Reset)`, `-3 dB`, `-6 dB`, `-12 dB`), `Toggle Stretch`, `Mute/Unmute`, and `Delete`.
- **Alternative considered**: Storing `clipId` in `ModalInputRouter` when parsing. Rejected because `ModalInputRouter` does not own `PlaylistModel` and resolving in `ProjectState` keeps parser pure and works identically from headless scripts.

### 2. Automation Curves, Breakpoint Editing, & Mixer "Create Automation Clip"

- **Pure C++20 coordinate seam (`src/model/Playlist.h/.cpp`)**:
  - Add `struct AutomationClipGeometry` (clip bounding box `x, y, w, h`, `clipStartTick`, `clipDurationTicks`, `viewStartTick`, `viewEndTick`) with deterministic pure methods:
    - `pointToPixel(const AutomationPoint&) -> {float px, float py}` (value `0.0` at bottom `y + h - pad`, `1.0` at top `y + pad`).
    - `pixelToPoint(float px, float py) -> AutomationPoint` (clamps `tickOffset` to `[0, clipDurationTicks]` and `value` to `[0.0f, 1.0f]`).
    - `hitTestPoint(const std::vector<AutomationPoint>&, float px, float py, float radiusPx = 7.0f) -> int` (returns index or `-1`).
    - Static pure helpers `insertAutomationPoint(points, newPt)`, `moveAutomationPoint(points, index, newTick, newVal)`, and `deleteAutomationPoint(points, index)` (keeps endpoints protected or preserves at least 2 points when deleting interior nodes, returning sorted, clamped points).
- **Undoable command**:
  - Add `cmd::SetAutomationPoints{uint32_t clipId = 0; std::vector<AutomationPoint> points;}`.
  - Undoable in `ProjectState`; validates `clip->kind == PlaylistClipKind::Automation`, clamps and sorts points, updates `clip->autoPoints`, and calls `rebuildAndPushPlaylistPlan()`.
  - Dragging a breakpoint wraps updates in `BeginUndoTransaction` on `mouseDown`, `SetAutomationPoints` on `mouseDrag`, and `CommitUndoTransaction` on `mouseUp` — coalescing the entire drag into 1 undo step.
- **Mixer "Create Automation Clip"**:
  - Add `cmd::CreateAutomationClipForStrip{int targetNodeId = 1; AutomationTargetKind targetKind = AutomationTargetKind::MixerGainDb; int64_t startTick = -1;}` (or construct `AddAutomationClip` in `ProjectState` via a dedicated undoable command so track selection and Playlist auto-open happen atomically in `ProjectState`!).
  - Using `cmd::CreateAutomationClipForStrip` in `ProjectState`:
    1. Computes the strip's current normalized value: for `MixerGainDb`, `clamp((gainDb + 60.0f) / 66.0f, 0.0f, 1.0f)`; for `MixerPan`, `clamp((pan + 1.0f) * 0.5f, 0.0f, 1.0f)`.
    2. Chooses `startTick`: if `startTick >= 0`, uses it; else if `playlistVisible_`, uses bar-aligned `focusedCursor_.playlistTick`; else Bar 1 (`0`).
    3. Finds the first Playlist track `0..kMaxPlaylistTracks-1` that has no clip overlapping `[startTick, startTick + 4 * kTicksPerBar)` (falling back to track `kMaxPlaylistTracks - 1` if all tracks overlap).
    4. Inserts a 4-bar (`4 * kTicksPerBar`) flat Automation clip with points `{(0, val), (4 * kTicksPerBar, val)}`, sets `playlistVisible_ = true`, and rebuilds the Playlist plan.
    5. Because it is a single undoable command, pressing `u` cleanly removes the clip.
- **Alternative considered**: Having `MixerPane` compute track placement itself. Rejected because `MixerPane` does not own `PlaylistModel` state and placing the logic in `ProjectState` makes it 100% unit-testable headlessly.

### 3. Mixer Pan Drag, Reset, Badges, `:rmsend`, & Horizontal Scroll

- **Undoable `:rmsend` (`cmd::RemoveMixerSend{int fromNode = 1; int toNode = 0;}`)**:
  - Implemented in `ProjectState::removeMixerSend(int fromNode, int toNode)` (undoable):
    - Validates `fromNode` in `1..16` and `toNode` in `0..16`.
    - Checks whether any edge matches `(fromNode, toNode)`. If none, sets `lastError_` `"No send/route from INS X to Y"` and returns `false`.
    - Simulates removal on a copy of `mixerEdges_`. Counts remaining non-sidechain outgoing edges from `fromNode`.
    - If `toNode == kMasterNodeId` and zero non-sidechain outgoing edges would remain, rejects with `"Cannot remove sole route to Master"` so an insert cannot be accidentally orphaned.
    - If `toNode != kMasterNodeId` and zero non-sidechain outgoing edges remain (e.g., removing a submix route), automatically inserts the default `MixerEdgeSpec{fromNode, kMasterNodeId, 1.0f, SendTapPoint::PostFader}` so audio still reaches Master.
    - Recompiles `MixerDag` via `rebuildAndPushPlan()`; rolls back on failure.
- **Pan drag & resets (`src/ui/MixerPane.h/.cpp`)**:
  - Extract `panBarBounds(int stripIndex)` and `panFromX(int stripIndex, int x)` (maps `[bar.x, bar.right]` linearly to `[-1.0f, +1.0f]`).
  - Track `enum class DragTarget { None, Fader, Pan } dragTarget_`.
  - On `mouseDown` in `faderTrackBounds(i)`: if `event.mods.isAltDown()` or `event.getNumberOfClicks() >= 2`, dispatch `cmd::SetFaderDb{target, 0.0f}` (undoable) without starting a drag; otherwise start a coalesced `BeginUndoTransaction` fader drag.
  - On `mouseDown` in `panBarBounds(i)`: if `event.mods.isAltDown()` or `event.getNumberOfClicks() >= 2`, dispatch `cmd::SetPan{target, 0.0f}` (undoable); otherwise start a coalesced `BeginUndoTransaction` pan drag.
  - Add headless parity helpers: `simulatePanDragSequence(int stripIndex, const std::vector<float>& pans)`, `simulateFaderReset(int stripIndex)`, `simulatePanReset(int stripIndex)`, `simulateStripWheelScroll(float deltaY)`.
- **Badges & right-click strip menu**:
  - Extend `StripSnapshot` with `bool armed = false; int primaryRouteTarget = 0; int sendCount = 0; bool hasSidechainOut = false; bool hasSidechainIn = false; std::vector<int> outgoingSendTargets;`.
  - Draw a red `REC` dot in the strip header when `armed == true`.
  - Draw a compact badge line above Mute/Solo showing non-default primary route (`->I5`), parallel send count (`S:2`), and sidechain indicator (`SC`).
  - Right-click anywhere on a strip opens a `juce::PopupMenu`: `Arm for Recording` / `Disarm Recording` (for inserts `1..16`), `Create Automation Clip (Gain)`, `Create Automation Clip (Pan)`, and a `Remove Send` submenu listing each removable outgoing destination.
- **Horizontal scrolling (`MixerStripViewport` pure C++20 seam)**:
  - Add pure helper struct `MixerStripViewport` (in `MixerPane.h` or `model/PaneLayout.h`, zero JUCE dependency):
    - `static constexpr int kMinStripWidth = 36;`
    - `int firstVisibleStrip = 0;`
    - `int visibleStripCount(int stripsAreaWidth) const noexcept` -> `clamp(stripsAreaWidth / kMinStripWidth, 1, kNumMixerNodes)`.
    - `void followSelectedStrip(int selectedStrip, int stripsAreaWidth) noexcept;`
    - `void scroll(int delta, int stripsAreaWidth) noexcept;`
  - When all 17 strips fit (`visibleCount == kNumMixerNodes`), `firstVisibleStrip` is `0` and layout matches current behavior. When narrowed alongside the 8-slot FX inspector, `visibleCount < 17`, `mouseWheelMove` over the strips area scrolls `firstVisibleStrip`, and `updateViewState` calls `followSelectedStrip(selectedStrip_, stripsAreaWidth())` whenever `selectedStrip_` changes.

### 4. Persistent `REC` Toggle Button & Native OS Save/Open Dialogs

- **Persistent `REC` button (`src/ui/TransportBar.h/.cpp`)**:
  - Always render the `REC` toggle button (red fill when `isRecording_`, dark control with red text/dot when idle) and an armed-insert badge (`ARM:I<n>` when `armedInsert_ > 0`, muted `ARM:--` when `0`) to the right of `SNAP`.
  - Clicking `REC` dispatches `cmd::ToggleRecording{}`. Add `simulateRecClick()` parity helper.
  - In `ProjectState::applyCommand(cmd::ToggleRecording)`: when starting recording with empty `outputPath`, generate a unique timestamped path inside a `recordings/` directory (relative to `currentProjectPath_`'s parent if saved, else `std::filesystem::temp_directory_path() / "leeos_recordings"`), e.g., `take_YYYYMMDD_HHMMSS.wav`, ensuring the directory exists via `std::filesystem::create_directories`. If no insert is armed (`armedInsert() <= 0`), report a clear error `"Arm a mixer insert first (:arm ins1 or right-click strip)"` rather than failing silently.
- **Native OS Save/Open Dialogs (`src/ui/IFileDialogBackend.h/.cpp`, `ProjectCommand.h`, `ProjectState.h/.cpp`, `WorkspaceComponent.h/.cpp`)**:
  - Extend `IFileDialogBackend` with 3 pure virtual methods:
    - `virtual void saveProjectFile(const std::string& initialDir, Callback onComplete) = 0;` (`*.leeos`, `saveMode | canSelectFiles | warnAboutOverwriting`)
    - `virtual void openProjectFile(const std::string& initialDir, Callback onComplete) = 0;` (`*.leeos`, `openMode | canSelectFiles`)
    - `virtual void saveExportWavFile(const std::string& initialDir, Callback onComplete) = 0;` (`*.wav`, `saveMode | canSelectFiles | warnAboutOverwriting`)
  - Extend `cmd::SaveProject` with `bool forceDialog = false;`, `cmd::LoadProject` with `bool forceDialog = false;`, and `cmd::ExportAudio` with `bool forceDialog = false;`.
  - Parser rules (`CommandParser.cpp`):
    - `:w` -> `SaveProject{"", false}`; `:w <path>` -> `SaveProject{path, false}`; `:w!` / `:save!` -> `SaveProject{"", true}`.
    - `:e` / `:open` (no args) or `:e!` / `:open!` -> `LoadProject{"", true}`; `:e <path>` -> `LoadProject{path, false}`.
    - `:export` (no args) or `:export!` -> `ExportAudio{"", Wav32Float, true}`; `:export! 16b` / `:export! 32f` -> `ExportAudio{"", fmt, true}`; `:export <path> [32f|16b]` -> `ExportAudio{path, fmt, false}`.
  - Extend `ProjectState::FileDialogRequest` with `enum class Kind { OpenAudio, OpenDirectory, SaveProject, OpenProject, SaveExportWav }` and `ExportFormat exportFormat`.
  - In `ProjectState::applyCommand`:
    - `SaveProject`: if `c.forceDialog || (c.path.empty() && currentProjectPath_.empty())`, enqueue `FileDialogRequest{Kind::SaveProject}` (and do not error). Otherwise call `saveToFile(c.path)` directly.
    - `LoadProject`: if `c.forceDialog || c.path.empty()`, enqueue `FileDialogRequest{Kind::OpenProject}`. Otherwise call `loadFromFile(c.path)`.
    - `ExportAudio`: if `c.forceDialog || c.path.empty()`, enqueue `FileDialogRequest{Kind::SaveExportWav, ..., c.format}`. Otherwise call `exportToWav(c.outputPath, c.format)`.
  - `WorkspaceComponent` consumes `FileDialogRequest` and invokes the corresponding `IFileDialogBackend` method; on confirmation, dispatches `SaveProject{*path, false}`, `LoadProject{*path, false}`, or `ExportAudio{*path, req.exportFormat, false}` (ensuring `.leeos` / `.wav` extension if omitted). In headless tests without a UI consumer, calling `saveToFile(path)` / `exportToWav(path, fmt)` directly or passing explicit paths continues to work synchronously.

### 5. Piano Roll Ghost Notes, Velocity Stalk Lane, & CommandBar History

- **Ghost Notes**:
  - Add `bool ghostNotesEnabled_ = true;` to `ProjectState` (default `true`, FL Studio convention), with `cmd::SetGhostNotes{CutSelfAction action = CutSelfAction::Toggle;}` (reusing `CutSelfAction::{Off, On, Toggle}` or a small `enum class ToggleAction`).
  - Bind `:ghost [on|off|toggle]` in `CommandParser` and Normal-mode `gG` (i.e. `g` prefix followed by `G` — does not collide with `gg`, `gp`, `gb`, `go`, `gr`, `gs`, `gv`, `gf`, `gn`, `gF`, `ga`) in `ModalInputRouter`.
  - In `PianoRollPane::updateViewState`: collect notes from all other channels (`ch != channelIndex_`) in the active pattern into `ghostNotes_` (read-only vector of `{startTick, durationTicks, midiNote}`).
  - In `PianoRollPane::paint`: when `ghostNotesEnabled_` is true, draw `ghostNotes_` in a muted low-alpha neutral tint before drawing the active channel's notes. Mouse hit-testing only checks `notes_`, guaranteeing ghost notes are strictly non-editable.
- **Velocity Stalk Lane**:
  - Reserve `kVelocityLaneHeight = 44` at the bottom of `PianoRollPane` (below the pitch grid, left-aligned with `gridArea` so X coordinates match 1:1 with `PianoRollGridGeometry`).
  - Pure C++20 seam in `src/model/PianoRoll.h/.cpp`: `struct VelocityLaneGeometry` with `x, y, width, height, firstVisibleTick, visibleTicks` and methods:
    - `velocityToY(float velocity) const noexcept`
    - `yToVelocity(int py) const noexcept` (clamped `[0.01f, 1.0f]`)
    - `hitTestStalk(const std::vector<PianoRollNote>& notes, int px, int hitRadiusPx = 6) const noexcept -> uint32_t` (returns nearest visible note ID within `hitRadiusPx`, or `0`).
  - Add undoable `cmd::SetNoteVelocity{int channel = 0; uint32_t noteId = 0; float velocity = 0.85f;}` and `PianoRollClip::setNoteVelocityById(uint32_t id, float velocity)`.
  - In `PianoRollPane`: left-click/drag in `velocityLaneBounds()` hits a note stalk, starts `BeginUndoTransaction`, dispatches `SetNoteVelocity` on move, and `CommitUndoTransaction` on release. Add `simulateVelocityStalkDrag(uint32_t noteId, const std::vector<float>& velocities)` parity helper.
- **CommandBar History (`src/model/ModalInputRouter.h/.cpp`)**:
  - Add `static constexpr std::size_t kMaxCommandHistory = 64;`, `std::vector<std::string> commandHistory_;`, `int historyCursor_ = -1;` (`-1` = live draft), and `std::string commandDraft_;`.
  - When `Enter` executes a non-empty command in `handleCommandBar`, push trimmed `commandBuffer_` to `commandHistory_` unless `commandHistory_.back() == cmd`, capping size at 64 (erasing oldest). Reset `historyCursor_ = -1` and `commandDraft_.clear()`.
  - On `key.isUp` in `handleCommandBar`: if `commandHistory_.empty()` do nothing; if `historyCursor_ == -1`, save `commandDraft_ = commandBuffer_` and set `historyCursor_ = size - 1`; else decrement `historyCursor_` (clamped `>= 0`); load `commandBuffer_ = commandHistory_[historyCursor_]`.
  - On `key.isDown` in `handleCommandBar`: if `historyCursor_ == -1` do nothing; increment `historyCursor_`; if `historyCursor_ >= size`, reset `historyCursor_ = -1` and restore `commandBuffer_ = commandDraft_`; else load `commandBuffer_ = commandHistory_[historyCursor_]`.
  - Any character edit, backspace, `Ctrl-u`, `Ctrl-w`, or `Escape` resets `historyCursor_ = -1` (preserving edited text as the new draft).

## Unit-Test Seams & Verification Strategy

| Subsystem | Pure C++20 Unit-Test Seam | Offscreen Headless UI Smoke Seam (`test_ui_smoke.cpp`) |
| --- | --- | --- |
| Audio clip commands & badges | `CommandParser::parse`, `ProjectState::applyCommand` with `SetClipRoute`/`SetClipGain`/`SetClipStretch{useCursorClip=true}` | `PlaylistPane::updateViewState` + offscreen `paint` + `PlaylistPane::simulateClipClick` |
| Automation curve editing | `AutomationClipGeometry::{pointToPixel, pixelToPoint, hitTestPoint}`, `insert/move/deleteAutomationPoint`, `cmd::SetAutomationPoints`, `cmd::CreateAutomationClipForStrip` | `PlaylistPane` breakpoint drag/add/delete parity helpers + offscreen `paint` |
| Mixer pan/reset/badges/`:rmsend`/scroll | `ProjectState::removeMixerSend`, `MixerDag::compile`, `MixerStripViewport` | `MixerPane::{simulatePanDragSequence, simulateFaderReset, simulatePanReset, simulateStripWheelScroll}` + narrow-width offscreen `paint` |
| Persistent REC & OS dialogs | `CommandParser::parse` (`:w!`, `:e`, `:e!`, `:export`, `:export!`), `ProjectState::consumeFileDialogRequest` | `TransportBar::simulateRecClick`, `MockFileDialogBackend` verifying `saveProjectFile`, `openProjectFile`, `saveExportWavFile` confirm & cancel flows |
| Ghost notes, velocity lane, history | `VelocityLaneGeometry`, `PianoRollClip::setNoteVelocityById`, `ModalInputRouter` `Up`/`Down` history + `gG` toggle | `PianoRollPane::simulateVelocityStalkDrag` + offscreen `paint` with ghost notes on/off |

**Verification Matrix:**
1. **Unit & Integration Tests**: Add targeted Catch2/test cases in existing model/parser/router/playlist/mixer/pianoroll test suites.
2. **Headless UI Smoke Tests**: Extend `tests/test_ui_smoke.cpp` (strictly offscreen `paint` into `juce::Image`, `MockFileDialogBackend`, zero real X11 windows).
3. **Deterministic Regression & Soak**: Verify existing golden-render null tests and headless soak suites remain green after Automation/Mixer/PianoRoll changes (zero audio-thread allocations, finite output, bit-identical persistence round-trip).
4. **4-Preset Sanitizer Matrix**: Run all 4 configured CMake build/test presets (Debug/Release, ASan+UBSan, TSan, RT-safety/alloc-guard) to confirm zero memory errors, zero data races, and zero RT-thread allocations.

## Risks / Trade-offs

- **[Risk] Narrow `MixerPane` horizontal scrolling hides non-visible strips from simultaneous view** → Mitigation: Only activate scrolling when `stripsAreaWidth < 17 * kMinStripWidth` (612 px); on wide windows all 17 strips remain visible simultaneously, and keyboard `h`/`l` navigation auto-scrolls the viewport to follow `cursor_.mixerStrip`.
- **[Risk] `:w` on an untitled project opening a file dialog could surprise headless scripts that expect an error** → Mitigation: Headless tests and scripts that pass an explicit path (`:w /tmp/foo.leeos`) or already have `currentProjectPath_` set bypass the dialog completely; `FileDialogRequest` is only queued when no path is given and no `currentProjectPath_` exists.
- **[Risk] Removing an insert's only outgoing edge via `:rmsend` could silently mute a channel** → Mitigation: Guard against removing the sole Master route with an explicit status error, and automatically restore a `0 dB` Master route if removing a non-Master submix route leaves an insert with zero non-sidechain audio outputs.
- **[Risk] Velocity stalk lane reduces vertical pitch space in short Piano Roll panes** → Mitigation: Hide the velocity lane gracefully if `PianoRollPane` height is `< 140 px` so pitch rows never collapse to zero height.
