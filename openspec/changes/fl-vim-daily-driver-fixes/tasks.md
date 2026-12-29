# Tasks: FL Studio + Vim Daily-Driver Fixes (Pass 1)

## 1. Lock-Free Playhead Seeking & Audio Engine Primitives (P0 #4)

- [x] 1.1 Add `AudioCommandType::SetPlayheadTick` in `src/engine/AudioTypes.h`, implement `TransportClock::seekToTick(int64_t tick) noexcept` in `src/engine/TransportClock.h/.cpp`, and handle `SetPlayheadTick` lock-free in `AudioEngine::processBlock` (`src/engine/AudioEngine.cpp`) with `voicePool_.allNotesOff()`, playlist clip state reset, optional `startPlaying`, and immediate telemetry refresh; verify via `TransportClock` and `AudioEngine` unit tests in `tests/test_clock_and_sampler.cpp` and `tests/test_engine_and_state.cpp`.
- [x] 1.2 Add `cmd::SetPlayheadTick` in `src/model/ProjectCommand.h`, mark it non-undoable in `ProjectState::isUndoableCommand`, and dispatch `AudioCommandType::SetPlayheadTick` in `ProjectState::applyCommand` (`src/model/ProjectState.cpp`); verify via headless `ProjectState` + `AudioEngine` seek tests in `tests/test_engine_and_state.cpp` and `tests/test_playlist_engine.cpp`.

## 2. Core Model & Undo Transaction Coalescing (P0 #7, #8, #3, P2)

- [x] 2.1 Add `cmd::BeginUndoTransaction`, `cmd::CommitUndoTransaction`, `cmd::ReorderMixerFx`, `cmd::MovePianoRollNote`, `cmd::NudgePianoRollVelocityRange`, `cmd::DeleteNoteAtCursor`, and `cmd::DeleteClipAtCursor` to `src/model/ProjectCommand.h` (plus `isLeft`/`isRight` on `KeyInput`), and implement them in `ProjectState` (`src/model/ProjectState.h/.cpp`), including undo transaction coalescing (`beginUndoTransaction()`/`commitUndoTransaction()` with auto-commit on mismatched undoable commands), `reorderMixerFxPlugin`, overlap delete (`findNoteAt`/`findClipAt`), and Pattern clip stamping using active pattern length (`lengthSteps * kTicksPerSixteenth` when `durationTicks <= 0`); verify via unit/integration tests in `tests/test_engine_and_state.cpp`, `tests/test_piano_roll.cpp`, and `tests/test_playlist.cpp`.
- [x] 2.2 Implement `PlaylistViewport` and extend `PlaylistGridGeometry` (with `firstVisibleTrack`, `firstVisibleBar`, `visibleBars` in `{4,8,16,32}`, and `pointToRulerTick`) in `src/model/Playlist.h/.cpp`, and implement `PianoRollViewport` + `PianoRollGridGeometry` (with `hitTestNoteEdge` `6 px` resize zone and `pointToRulerTick`) in `src/model/PianoRoll.h/.cpp`; verify all coordinate mappings, clamping across 16 tracks × 256 bars, and edge hit-testing via pure C++20 unit tests in `tests/test_playlist.cpp` and `tests/test_piano_roll.cpp`.

## 3. Modal Input Router, `PLAY` Key-Up Tracking & P1/P2 Vim Ergonomics (P0 #2, #3, #4, #7, #12, #13, P2)

- [x] 3.1 Implement pure C++20 `HeldKeyTracker` (key-down repeat deduplication + injectable `pollReleased` callback) and wire `WorkspaceComponent::keyStateChanged(bool)` (`src/ui/WorkspaceComponent.h/.cpp`) to emit `KeyInput{..., isKeyUp = true}` in `PLAY` mode and clear held keys on `Esc`/mode exit; verify via unit tests in `tests/test_vim_router.cpp` and offscreen UI smoke tests in `tests/test_ui_smoke.cpp`.
- [x] 3.2 Update `ModalInputRouter` (`src/model/ModalInputRouter.h/.cpp`) for:
  - Overlap `x` delete (`DeleteNoteAtCursor` / `DeleteClipAtCursor`) and active-pattern-length Pattern clip stamping (`durationTicks = 0`).
  - Mixer FX keys (`1`–`8` or `Ctrl-j`/`Ctrl-k` select `cursor_.fxSlot`, `b` bypass, `x` remove, `J`/`K` reorder down/up, `go` open, `gr` reload).
  - Piano Roll `#12` (`VISUAL` `K`/`J`/`Ctrl-k`/`Ctrl-j` stay in `VISUAL` with counts & updated pitch bounds, `NORMAL` single-note `[count]K`/`J`, `VISUAL` `-`/`=` velocity nudge, `]c`/`[c` channel switching).
  - Center-stack `Ctrl-w j`/`k` walking `[ChannelRack, PianoRoll?, Playlist?]` (`#13`).
  - Arrow keys (`Left`/`Right`/`Up`/`Down` -> `h`/`l`/`k`/`j` outside modals), `gg`/`G` top/bottom motions, `g<Space>` seek & play from cursor, `pendingOperatorString()` (`showcmd`), and `openCommandBarWithText(...)`.
  - Verify every binding and edge case in `tests/test_vim_router.cpp`.

## 4. Playlist Viewport Scroll/Zoom, Ruler & Channel Rack Scroll (P0 #1, #4, #5)

- [x] 4.1 Wire `PlaylistViewport` and a clickable bar/beat ruler (`kRulerHeight = 20`) into `PlaylistPane` (`src/ui/PlaylistPane.h/.cpp`): auto-follow cursor on `updateViewState`, handle `mouseWheelMove` (`Wheel` vertical tracks, `Shift+Wheel` horizontal bars, `Ctrl+Wheel` zoom `{4,8,16,32}`), render scrolled/zoomed clips/grid/visual/playhead/drag-ghosts across all 16 tracks and 256 bars, and add headless `simulateRulerClick` / `simulateWheelScroll` helpers; verify in `tests/test_ui_smoke.cpp`.
- [x] 4.2 Add `scrollRow_` vertical viewport scrolling to `ChannelRackPane` (`src/ui/ChannelRackPane.h/.cpp`) that auto-follows `cursor_.channel`, responds to `mouseWheelMove`, and offsets `rowBounds`, `targetRowForY`, clicks, right-click fill menu, and file drops across all 32 channels; verify scrolled hit-testing and rendering in `tests/test_ui_smoke.cpp`.

## 5. Piano Roll Audition, Mouse Drag/Resize, Right-Click Delete, Scroll/Zoom & Ruler (P0 #4, #6)

- [x] 5.1 Wire `PianoRollViewport`, clickable bar/beat ruler, left `keyStrip` click audition, right-click delete on existing notes, left-drag body to move (`cmd::MovePianoRollNote`), left-drag right edge (`6 px` hit zone) to resize (`cmd::ResizeNote`), and `mouseWheelMove` (`Wheel` pitch scroll, `Shift+Wheel` horizontal scroll, `Ctrl+Wheel` horizontal zoom) into `PianoRollPane` (`src/ui/PianoRollPane.h/.cpp`), plus timed audition auto-release (`~180 ms` via `WorkspaceComponent::timerCallback`) on placement, transposition, and key-strip clicks; verify all interactions and zero stuck audition notes via headless helpers in `tests/test_ui_smoke.cpp`.

## 6. Mixer 8-Slot FX Inspector, Undo Coalescing, Statusline & Fuzzy Palette (P0 #3, #8, #16, P2)

- [x] 6.1 Add the 8-slot FX inspector column on the right side of `MixerPane` (`src/ui/MixerPane.h/.cpp`) showing plugin name, bypass LED, and crashed badge for the focused strip (click slot to select + open GUI, click LED to toggle bypass, right-click context menu for open/bypass/reorder/remove), and wrap continuous fader drags in `BeginUndoTransaction` / `CommitUndoTransaction`; verify FX inspector clicks and single-undo fader drags in `tests/test_ui_smoke.cpp`.
- [x] 6.2 Wrap continuous `TransportBar` BPM drags (`src/ui/TransportBar.h/.cpp`) in `BeginUndoTransaction` / `CommitUndoTransaction` (`mouseDown` -> `mouseDrag` -> `mouseUp`); verify single-undo BPM drags in `tests/test_ui_smoke.cpp`.
- [x] 6.3 Update `StatuslineBar` (`src/ui/StatuslineBar.h/.cpp`) to render `router.fuzzyQuery()` in `PALETTE` mode and display `pendingOperatorString()` (`showcmd`: `g`, `Ctrl-w`, `]`, `[`), update `FuzzyPaletteOverlay` (`src/ui/FuzzyPaletteOverlay.h/.cpp`) for mouse hover + click activation, and update `WorkspaceComponent::rebuildFuzzyEntries()` & `executeFuzzyEntry()` (`src/ui/WorkspaceComponent.cpp`) to prefill `:param <ch> 0 <name> ` on `"param:"` entries and include Playlist/Pattern/Export/Recording actions; verify in `tests/test_fuzzy_palette.cpp` and `tests/test_ui_smoke.cpp`.

## 7. Documentation Synchronization (Wiki + Task-Based Docs + README)

- [x] 7.1 Update deep-reference wiki pages in `docs/wiki/`: `Modes-and-Keybindings.md` (fix Browser `Enter` mismatch, document arrow keys, `gg`/`G`, `g<Space>`, `showcmd`, `Ctrl-w j`/`k` center stack, Mixer FX keys, Piano Roll `VISUAL` transpose/velocity & `]c`/`[c`, `PLAY` key-up), `Piano-Roll.md` (audition, drag/resize, right-click delete, scroll/zoom, ruler seek), `Playlist-and-Stretch.md` (scroll/zoom 16×256, ruler seek, overlap `x` delete, pattern-length stamping), `Mixer-and-Signal-Flow.md` (8-slot FX inspector, reorder, coalesced fader undo), and `Ex-Commands-Reference.md` (any new/updated command notes). Use Mermaid diagrams only (zero ASCII art).
- [x] 7.2 Update task-based docs (`docs/index.md`, `docs/keywords.md`, and relevant `docs/workflows/` guides) plus `README.md` to mirror all new keybindings, mouse interactions, and workflows; verify all internal markdown links resolve cleanly.

## 8. Full System Soak, Golden Regression & 4-Preset Sanitizer Verification

- [x] 8.1 Add headless system soak assertions in `tests/test_phase3_soak.cpp` covering repeated `SetPlayheadTick` seeks and `ReorderMixerFx` during live Song playback (zero NaN/Inf, zero dropped audio invariants), and run full test suites across all 4 CMake presets (`build`, `build-asan`, `build-tsan`, `build-rtsan`) via `ctest --output-on-failure`, confirming 100% pass rate including golden-render regression tests and zero RTSan/ASan/TSan findings.
