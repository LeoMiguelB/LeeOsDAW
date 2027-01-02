# Tasks: Exit Confirmation Prompt for Unsaved Project Changes

**Change:** `exit-confirmation-prompt` (Issue #50)

> Do NOT build locally or run tests locally unless explicitly required. Write the tests; CI runs them.

## 1. Pure Model & Ex-Command Layer

- [x] **1.1 Add `InputMode::ExitConfirm`, `cmd::Quit::force`, and `cmd::WriteAndQuit`**
  - Files: `src/model/ProjectCommand.h`, `src/model/CommandParser.cpp`, `src/ui/Theme.h`
  - Append `InputMode::ExitConfirm` (return `"EXIT CONFIRM"` in `inputModeName`), map to `kModeCommand` in `theme::modeColour`.
  - Add `bool force = false;` to `cmd::Quit` and add `struct WriteAndQuit {};` to `ProjectCommand`.
  - Parse `:q` / `:quit` -> `cmd::Quit{false}`, `:q!` / `:quit!` -> `cmd::Quit{true}`, `:wq` -> `cmd::WriteAndQuit{}` (reject extra args).

- [x] **1.2 Add `ExitConfirmModel` and router modal helpers**
  - Files: `src/model/ExitConfirmModel.h`, `src/model/ExitConfirmModel.cpp`, `src/model/ModalInputRouter.h`, `CMakeLists.txt`
  - Implement `ExitConfirmChoice`, `ExitConfirmAction`, and `ExitConfirmModel` (`open`, `close`, `isOpen`, `selected`, `projectLabel`, `setSelected`, `moveSelection`, `handleKey`, `activateChoice`).
  - Add `openExitConfirm()` and `closeExitConfirm()` to `ModalInputRouter`.
  - Register `src/model/ExitConfirmModel.cpp` in `leeos_engine`.

- [x] **1.3 Implement dirty-state tracking and quit/write-quit semantics in `ProjectState`**
  - Files: `src/model/ProjectState.h`, `src/model/ProjectState.cpp`
  - Add `dirty_`, `exitConfirmationRequested_`, `pendingQuitAfterSave_` and public accessors/mutators (`isDirty`, `markDirty`, `clearDirty`, `exitConfirmationRequested`, `clearExitConfirmationRequest`, `pendingQuitAfterSave`, `cancelPendingQuitAfterSave`).
  - Exclude `cmd::WriteAndQuit` from `isUndoableCommand`.
  - Mark dirty on undoable commands, committed undo transactions, successful structural commands (`CreateNewPattern`, `DeleteChannel`, `CloneChannel`, `MoveChannel`), and successful direct mutators (`undo`, `redo`, plugin/FX/mixer/recording helpers).
  - Clear `dirty_` only on successful `saveToFile` and `loadFromFile`.
  - Handle `cmd::Quit{false}`, `cmd::Quit{true}`, `cmd::WriteAndQuit{}`, and `pendingQuitAfterSave_` completion in `cmd::SaveProject`.

- [x] **1.4 Unit tests for dirty state, parser, quit flows, and `ExitConfirmModel`**
  - Files: `tests/test_exit_confirmation.cpp`, `CMakeLists.txt`
  - Register `tests/test_exit_confirmation.cpp` in `leeos_tests`.
  - Test cases:
    - Fresh `ProjectState`: `isDirty() == false`.
    - `MoveCursor` / `TogglePlay` / `TogglePianoRoll` on clean state -> `isDirty() == false`.
    - `ToggleStep` / `SetBpm` / `CreateNewPattern` -> `isDirty() == true`.
    - `saveToFile(validPath)` -> `isDirty() == false`; `saveToFile(invalidPath)` preserves `true`.
    - `loadFromFile(validPath)` -> `isDirty() == false`; `loadFromFile(missingPath)` preserves `true`.
    - `CommandParser::parse(":q")` -> `Quit{false}`, `":q!"` -> `Quit{true}`, `":wq"` -> `WriteAndQuit{}`, extra args -> error.
    - `Quit{false}` clean -> `quitRequested() == true`; dirty -> `exitConfirmationRequested() == true && quitRequested() == false`.
    - `Quit{true}` dirty -> `quitRequested() == true && exitConfirmationRequested() == false`.
    - `WriteAndQuit{}` with saved path -> saves, clears dirty, sets `quitRequested() == true`.
    - `WriteAndQuit{}` with unwritable path -> stays open (`quitRequested() == false`), preserves dirty, sets `lastError()`.
    - `WriteAndQuit{}` untitled -> `pendingQuitAfterSave() == true` + `SaveProject` file dialog request; `cancelPendingQuitAfterSave()` clears flag.
    - `ExitConfirmModel`: default `SaveAndQuit`, `Tab`/`Shift+Tab`/`h`/`l`/`j`/`k`/arrows wrap cleanly, `Enter`/`Space` activates selected, `Esc`/`c` returns `Cancel`, `s` returns `SaveAndQuit`, `d` returns `DiscardAndQuit`.

## 2. UI Overlay, Window Title & Unified Quit Routing

- [x] **2.1 Create `ExitConfirmOverlay`**
  - Files: `src/ui/ExitConfirmOverlay.h`, `src/ui/ExitConfirmOverlay.cpp`, `CMakeLists.txt`
  - Render semi-transparent backdrop, `460 x 190` centered modal, header, project message, shortcut hint, and 3 buttons (`Save & Quit`, `Discard & Quit`, `Cancel`) following approved wireframe in `design.md`.
  - Register `src/ui/ExitConfirmOverlay.cpp` in `leeos_ui`.

- [x] **2.2 Wire `ExitConfirmOverlay`, `requestQuit()`, and title callback in `WorkspaceComponent`**
  - Files: `src/ui/WorkspaceComponent.h`, `src/ui/WorkspaceComponent.cpp`
  - Add `exitConfirmModel_`, `exitConfirmOverlay_`, `onTitleStateChanged_`, `lastNotifiedDirty_`, `lastNotifiedPath_`.
  - Add `requestQuit()` routing through `dispatchCommand(cmd::Quit{false})`.
  - Intercept keys in `handleKeyInput` when `router_.mode() == InputMode::ExitConfirm`; clear `heldKeys_` and send `AllNotesOff` when opening over `PlayQwerty`.
  - Dispatch `cmd::WriteAndQuit{}`, `cmd::Quit{true}`, or close modal based on `ExitConfirmAction`.
  - In `launchOsSaveProjectDialog()` callback, call `state_.cancelPendingQuitAfterSave()` when dialog is cancelled/empty.
  - Update `dispatchCommand` to open modal on `exitConfirmationRequested()` and invoke quit callback on `quitRequested()`.
  - Sync overlay and title callback in `refreshViews()`.

- [x] **2.3 Wire `MainWindow` title `*` indicator and `systemRequestedQuit()` in `src/main.cpp`**
  - Files: `src/main.cpp`
  - Register `onTitleStateChanged` callback to call `updateWindowTitle(dirty, path)` (appends `*` when dirty).
  - Route `LeeOsDAWApplication::systemRequestedQuit()` through `mainWindow_->workspace()->requestQuit()` when available.

- [x] **2.4 Headless UI smoke tests**
  - Files: `tests/test_ui_smoke.cpp`
  - Test cases:
    - Clean `WorkspaceComponent::requestQuit()` calls quit callback immediately without opening overlay.
    - Dirty `WorkspaceComponent::requestQuit()` opens `ExitConfirmOverlay` and does not call quit callback.
    - `Esc` dismisses modal and leaves app running.
    - `Save & Quit` on untitled project opens Save As via mock `IFileDialogBackend`; returning `std::nullopt` aborts quit and keeps modal closed.
    - `onTitleStateChanged` fires with `dirty == true` after edit and `dirty == false` after save/load.

## 3. Documentation (All 5 Targets)

- [x] **3.1 Update documentation for `:q!`, `:wq`, dirty indicator, and exit confirmation**
  - `docs/wiki/`: `UPDATE` — update `docs/wiki/Ex-Commands-Reference.md` (`:q` / `:quit`, `:q!`, `:wq`, dirty-check behaviour) and `docs/wiki/Getting-Started.md` (mention `*` indicator and unsaved prompt).
  - `docs/index.md`: `N/A` (or `UPDATE` if exit/save link summary exists — verify during apply).
  - `docs/keywords.md`: `UPDATE` — add `:q!`, `:wq`, `force quit`, `save and quit`, `unsaved changes`, `dirty` rows.
  - `docs/workflows/`: `UPDATE` — update `docs/workflows/navigate-and-customize.md` quit table and exit confirmation note.
  - `README.md`: `UPDATE` — add `:q!`, `:wq` to the Ex Commands Reference summary line.
