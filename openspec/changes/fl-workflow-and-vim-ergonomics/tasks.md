# Tasks

## 1. FL-Style Transport Stop/Rewind vs. Pause-in-Place

- [x] 1.1 Add `cmd::TogglePause` in `src/model/ProjectCommand.h`, update `AudioEngine::processBlock` (`src/engine/AudioEngine.cpp`) so Stop-and-rewind emits `AllNotesOff` and resets `EngineTelemetry` immediately to tick `0` (`1:1:1`, step `0`), and update `ProjectState::applyCommand` (`src/model/ProjectState.cpp`) so `TogglePlay` stops with rewind (`boolValue2 = true`) and `TogglePause` halts in place (`boolValue2 = false`) while sending `AllNotesOff`.
- [x] 1.2 Bind `Ctrl+Space` to `cmd::TogglePause` in `src/model/ModalInputRouter.cpp` (keeping `Space` as `cmd::TogglePlay`), add a Pause control button to `src/ui/TransportBar.h/.cpp` (and ensure `PLAY`/`STOP` matches rewind semantics), and verify Stop-rewind vs. Pause-resume tests pass in `tests/test_clock_and_sampler.cpp`, `tests/test_engine_and_state.cpp`, and `tests/test_vim_router.cpp`.

## 2. Configurable Timeline Grid Snap (`GridSnap`)

- [x] 2.1 Create pure C++20 `src/model/GridSnap.h` defining `GridSnap` (`bar`, `1/2`, `1/4`, `1/8`, `1/16`, `1/32`, `1/3`, `1/6`, `none` -> `3840`, `1920`, `960`, `480`, `240`, `120`, `640`, `320`, `15` micro-step), token parser, label formatter, and cycle helper, plus unit tests verifying exact 960 PPQN tick math and triplet divisions in `tests/test_vim_router.cpp`.
- [x] 2.2 Store `pianoRollSnap` (default `1/16`) and `playlistSnap` (default `bar`) in `ProjectState` (`src/model/ProjectState.h/.cpp`), add `cmd::SetGridSnap` and `:snap [pr|pl] <val>` in `src/model/CommandParser.cpp`, bind `gs` in `src/model/ModalInputRouter.cpp` to cycle the active pane's snap, pass live snap ticks through `GridContext` in `src/ui/WorkspaceComponent.cpp`, render grid lines from active snap in `src/ui/PianoRollPane.cpp` and `src/ui/PlaylistPane.cpp`, display active snap in `src/ui/TransportBar.cpp`, and verify with parser/router/state tests in `tests/test_vim_router.cpp` and `tests/test_ui_smoke.cpp`.

## 3. Channel Rename (`:rename` and `R`)

- [x] 3.1 Add undoable `cmd::RenameChannel` in `src/model/ProjectCommand.h`, `:rename [ch] <name>` in `src/model/CommandParser.cpp` (rejecting empty names), and `ProjectState` handling (`src/model/ProjectState.cpp`); wire Normal-mode `R` in `src/model/ModalInputRouter.cpp` to enter `CommandBar` prefilled with `:rename <ch> `; verify rename, undo/redo, empty-name rejection, and `.leeos` v2 persistence in `tests/test_engine_and_state.cpp` and `tests/test_vim_router.cpp`.

## 4. Bulk Visual Note and Clip Resize

- [x] 4.1 Implement `PianoRollClip::resizeRange` (`src/model/PianoRoll.h/.cpp`, min duration `1` tick) and `PlaylistModel::resizeRange` (`src/model/Playlist.h/.cpp`, min duration `240` ticks), plus undoable `cmd::ResizePianoRollRange` and `cmd::ResizePlaylistRange` in `src/model/ProjectCommand.h` and `src/model/ProjectState.cpp`; bind `[count]>` and `[count]<` in `VISUAL` mode (`src/model/ModalInputRouter.cpp`) keeping `VISUAL` mode active for iterative prolonging/shortening; verify unit and undo tests in `tests/test_piano_roll.cpp`, `tests/test_playlist.cpp`, and `tests/test_vim_router.cpp`.

## 5. Start and End Jump Motions (`0`, `^`, `$`)

- [x] 5.1 Bind `0` (only when `pendingCount_ == 0`), `^`, and `$` in both `NORMAL` and `VISUAL` modes across all five panes (`ChannelRack`, `PianoRoll`, `Playlist`, `Mixer`, `Browser`) inside `src/model/ModalInputRouter.cpp`, extending `visual_` endpoints in `VISUAL` mode; verify `0` vs. `10l`, `^`, `$`, and 100k-keystroke fuzz stability in `tests/test_vim_router.cpp` and `tests/test_phase3_model.cpp`.

## 6. Resizable Docked Panes (`PaneLayout`)

- [x] 6.1 Create pure C++20 `src/model/PaneLayout.h/.cpp` (added to `leeos_engine` in `CMakeLists.txt`) owning split ratios, minimum clamping, `computeRects()`, `hitTestSplitter()`, `dragSplitter()`, `adjustWidth()`, `adjustHeight()`, and `equalize()`, with headless unit tests covering clamping, hit-testing, and equalize in `tests/test_ui_smoke.cpp`.
- [x] 6.2 Wire `PaneLayout` into `src/ui/WorkspaceComponent.h/.cpp` for draggable mouse splitters and `Ctrl-w < / > / + / - / =` bindings in `src/model/ModalInputRouter.cpp` (`cmd::ResizePane`); verify keyboard resize, equalize, and simulated splitter drag in offscreen `1280x720` smoke tests in `tests/test_ui_smoke.cpp`.

## 7. Channel Rack FL-Style Piano Roll Mini-Preview

- [x] 7.1 Add `showStepViewOverride` toggle via `cmd::ToggleStepView`, `:stepview`, and Normal-mode `gv`; update `src/ui/ChannelRackPane.h/.cpp` to render pitch-and-time-scaled mini note bars (with slide highlight and playhead) automatically on rows containing Piano Roll notes, and route mini-preview click (`simulateMiniPreviewClick`) or `Enter` on that row to open and focus `PianoRollPane` for that channel; verify offscreen rendering, click-to-Piano-Roll, and `gv` toggle in `tests/test_ui_smoke.cpp`.

## 8. Docs, Golden Regressions & Sanitizer Matrix

- [x] 8.1 Update `docs/wiki/Modes-and-Keybindings.md`, `docs/wiki/Ex-Commands-Reference.md`, `docs/wiki/Piano-Roll.md`, `docs/wiki/Playlist-and-Stretch.md`, `docs/wiki/Home.md`, and `README.md` with Mermaid diagrams only (zero ASCII art) documenting `Space`/`Ctrl+Space`, `:snap`/`gs`, `:rename`/`R`, Visual `<`/`>`, `0`/`^`/`$`, `Ctrl-w <>+-=`/splitters, and Channel Rack PR mini-preview (`:stepview`/`gv`); verify all wiki links resolve cleanly.
- [x] 8.2 Build and pass all four CMake presets (`default`, `radsan`, `asan-ubsan`, `tsan`) confirming Phase 1–3 golden null tests remain `< 1e-6f`, soak tests pass, and zero RT violations, races, leaks, or UB occur in new code.

## Workflow follow-up

- Sync delta specs and archive `fl-workflow-and-vim-ergonomics` once implementation and all verification checks pass.
