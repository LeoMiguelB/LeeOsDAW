# Design: Exit Confirmation Prompt for Unsaved Project Changes

**Issue:** #50 (`feat` / `ui`)
**Target base branch:** `main` (`6710a0c`) — note: worktree branch `t3/stage-1-50-exit-confirmation-prompt` currently sits at `5a7f5c8` (ahead of `6710a0c`). See `Approvals & Open Questions`.

## Architecture Overview

```mermaid
flowchart TD
    Close["Window close button<br/>MainWindow::closeButtonPressed()"] --> SysQuit["LeeOsDAWApplication::systemRequestedQuit()"]
    SysQuit --> ReqQuit["WorkspaceComponent::requestQuit()"]
    ExQ[":q / :quit"] --> CmdQ["cmd::Quit{false}"]
    ExQBang[":q! / :quit!"] --> CmdQForce["cmd::Quit{true}"]
    ExWQ[":wq"] --> CmdWQ["cmd::WriteAndQuit{}"]

    ReqQuit --> CmdQ
    CmdQ --> State["ProjectState::applyCommand"]
    CmdQForce --> State
    CmdWQ --> State

    State -->|"isDirty() == false or force"| DoQuit["quitRequested_ = true"]
    State -->|"isDirty() == true and !force"| Confirm["exitConfirmationRequested_ = true"]
    State -->|"WriteAndQuit + untitled"| SaveAs["pendingQuitAfterSave_ = true<br/>FileDialogRequest::SaveProject"]
    State -->|"WriteAndQuit + has path"| SaveNow["saveToFile(currentProjectPath_)"]

    SaveNow -->|"ok"| DoQuit
    SaveNow -->|"error"| Stay["stay open, show lastError_"]
    SaveAs -->|"user saves & ok"| DoQuit
    SaveAs -->|"user cancels / error"| ClearPending["pendingQuitAfterSave_ = false<br/>stay open"]

    Confirm --> Modal["ExitConfirmOverlay (InputMode::ExitConfirm)<br/>backed by ExitConfirmModel"]
    Modal -->|"Save & Quit"| CmdWQ
    Modal -->|"Discard & Quit"| CmdQForce
    Modal -->|"Cancel / Esc"| Dismiss["close modal, stay open"]

    DoQuit --> AppQuit["onQuitRequested_() -> JUCEApplication::quit()"]
```

## Wireframe: Exit Confirmation Modal (`ExitConfirmOverlay`)

Centered modal overlay drawn over a semi-transparent backdrop (`0xaa0b0c10`), styled with `src/ui/Theme.h` palette constants (`kBgPane`, `kBgHeader`, `kBorderFocused`, `kTextPrimary`, `kTextMuted`, `kAccent`, `kError`, `kBgControl`).

```mermaid
flowchart TB
    subgraph Backdrop["Semi-transparent full-workspace backdrop (0xaa0b0c10)"]
        subgraph Modal["ExitConfirmOverlay modal (460 x 190 px, centered, 1 px kBorderFocused border)"]
            direction TB
            Header["Header Bar (36 px, kBgHeader)<br/>Title: 'Unsaved Changes'"]
            Body["Message Area (88 px, kBgPane)<br/>Line 1: 'You have unsaved changes in <project name or Untitled>.'<br/>Line 2 (muted): 'Save your project before quitting?'<br/>Hint line: '[←/→ / Tab] Select   [Enter] Confirm   [Esc] Cancel   (s/d/c)'"]
            subgraph Buttons["Action Row (48 px, 12 px horizontal padding, 10 px gap)"]
                direction LR
                BtnSave["Save & Quit (s)<br/>138 x 32 px<br/>focused: kAccent border"]
                BtnDiscard["Discard & Quit (d)<br/>138 x 32 px<br/>focused: kError border"]
                BtnCancel["Cancel (c / Esc)<br/>138 x 32 px<br/>focused: kBorderFocused border"]
            end
        end
    end
```

### Concrete Layout Spec (`ExitConfirmOverlay::computeLayout()`)

| Region | Bounds / Rule | Notes |
|--------|---------------|-------|
| Backdrop | Full `getLocalBounds()` | Fills `juce::Colour(0xaa0b0c10)`; clicks outside modal are ignored (modal stays open). |
| Modal | `460 x 190 px`, centered (`modal.setCentre(bounds.getCentre())`), clamped to `bounds.reduced(16)` | `kBgPane` fill, `1 px` `kBorderFocused` outline, `6 px` corner radius. |
| Header | Top `36 px` of modal | `kBgHeader` fill, left-aligned bold title `"Unsaved Changes"`. |
| Body | Middle `88 px` | Displays project display name (filename or `"Untitled"`), muted prompt, and concise shortcut hint. |
| Button Row | Bottom `48 px`, `12 px` side padding, `10 px` gap | Three equal-width buttons (`Save & Quit`, `Discard & Quit`, `Cancel`), `32 px` tall. Focused button shows `2 px` highlight border (`kAccent` / `kError` / `kBorderFocused`) and `kBgControl` fill. |

Default selection on open: **`Save & Quit`** (safest action; pressing `Enter` saves before quitting).

## Target Files & Exact Public Symbol Signatures

### 1. `src/model/ProjectCommand.h`
- Add `InputMode::ExitConfirm` to `enum class InputMode : uint8_t` (append at end so existing values do not shift) and return `"EXIT CONFIRM"` in `inputModeName(InputMode)`.
- Update `cmd::Quit`:
  ```cpp
  struct Quit
  {
      bool force = false;
  };
  ```
- Add:
  ```cpp
  struct WriteAndQuit
  {
  };
  ```
- Add `cmd::WriteAndQuit` to the `ProjectCommand` `std::variant`.

### 2. `src/model/CommandParser.cpp`
- `:q` / `:quit` -> `cmd::Quit{false}` (reject extra tokens with `"Usage: :quit"`).
- `:q!` / `:quit!` -> `cmd::Quit{true}` (reject extra tokens with `"Usage: :q!"`).
- `:wq` -> `cmd::WriteAndQuit{}` (reject extra tokens with `"Usage: :wq"`).

### 3. `src/model/ExitConfirmModel.h` & `src/model/ExitConfirmModel.cpp` (new pure headless model)
```cpp
namespace leeos
{

enum class ExitConfirmChoice : uint8_t
{
    SaveAndQuit = 0,
    DiscardAndQuit = 1,
    Cancel = 2
};

enum class ExitConfirmAction : uint8_t
{
    None,
    SaveAndQuit,
    DiscardAndQuit,
    Cancel
};

class ExitConfirmModel
{
public:
    void open(std::string projectLabel = "Untitled") noexcept;
    void close() noexcept;

    bool isOpen() const noexcept { return open_; }
    ExitConfirmChoice selected() const noexcept { return selected_; }
    const std::string& projectLabel() const noexcept { return projectLabel_; }

    void setSelected(ExitConfirmChoice choice) noexcept { selected_ = choice; }
    void moveSelection(int delta) noexcept; // wraps modulo 3

    ExitConfirmAction handleKey(const KeyInput& key) noexcept;
    ExitConfirmAction activateChoice(ExitConfirmChoice choice) noexcept;

private:
    bool open_ = false;
    ExitConfirmChoice selected_ = ExitConfirmChoice::SaveAndQuit;
    std::string projectLabel_ = "Untitled";
};

} // namespace leeos
```
- Key bindings in `handleKey`:
  - `Esc` -> `Cancel`
  - `Tab` / `Right` / `Down` / `l` / `j` -> `moveSelection(+1)`, returns `None`
  - `Shift+Tab` / `Left` / `Up` / `h` / `k` -> `moveSelection(-1)`, returns `None`
  - `Enter` / `Space` -> activates current `selected_`
  - `s` / `S` -> `SaveAndQuit`
  - `d` / `D` -> `DiscardAndQuit`
  - `c` / `C` -> `Cancel`

### 4. `src/model/ModalInputRouter.h`
- Mirror `openHelp()` / `closeHelp()` (around lines 155-205):
  - `void openExitConfirm() noexcept;` (sets `mode_ = InputMode::ExitConfirm`, clears pending counts/prefixes/visual selection)
  - `void closeExitConfirm() noexcept;` (returns `mode_` to `InputMode::Normal` if currently `ExitConfirm`)

### 5. `src/model/ProjectState.h` & `src/model/ProjectState.cpp`
- New public accessors & helpers:
  ```cpp
  bool isDirty() const noexcept { return dirty_; }
  void markDirty() noexcept { dirty_ = true; }
  void clearDirty() noexcept { dirty_ = false; }

  bool exitConfirmationRequested() const noexcept { return exitConfirmationRequested_; }
  void clearExitConfirmationRequest() noexcept { exitConfirmationRequested_ = false; }

  bool pendingQuitAfterSave() const noexcept { return pendingQuitAfterSave_; }
  void cancelPendingQuitAfterSave() noexcept { pendingQuitAfterSave_ = false; }
  ```
- New private fields:
  - `bool dirty_ = false;`
  - `bool exitConfirmationRequested_ = false;`
  - `bool pendingQuitAfterSave_ = false;`
- Dirty-state transition rules:
  - Constructor: `dirty_ = false`.
  - `isUndoableCommand(cmd)`: add `!std::holds_alternative<cmd::WriteAndQuit>(cmd)`.
  - `applyCommand(cmd)`: when `isUndoableCommand(cmd)` is `true` and `!inUndoTransaction_`, call `markDirty()`. Inside an undo transaction, `commitUndoTransaction()` calls `markDirty()` when `mutated == true`.
  - Also call `markDirty()` on project-mutating commands NOT in `isUndoableCommand`:
    - `cmd::CreateNewPattern`
    - `cmd::DeleteChannel` (only when `deleteChannel` returns `true`)
    - `cmd::CloneChannel` (only when `cloneChannel` returns `true`)
    - `cmd::MoveChannel` (only when `moveChannel` returns `true`)
  - Also call `markDirty()` in direct mutators when mutation succeeds:
    - `undo()`, `redo()` (when returning `true`)
    - `setChannelInstrumentPlugin`, `appendMixerFxPlugin`, `toggleMixerFxBypass`, `removeMixerFxPlugin`, `reorderMixerFxPlugin`, `setPluginParamNormalized`
    - `addMixerEdge`, `addMixerSend`, `removeMixerSend`
    - `stopRecordingAndImportClip` (when a clip is imported)
  - `saveToFile(path)`: on `res.ok == true`, set `dirty_ = false`; on failure, preserve `dirty_`.
  - `loadFromFile(path)`: on `res.ok() == true`, set `dirty_ = false`; on failure, preserve `dirty_`.
  - `cmd::Quit`:
    - If `c.force || !dirty_`: `exitConfirmationRequested_ = false; pendingQuitAfterSave_ = false; quitRequested_ = true;`
    - Else (`dirty_ && !c.force`): `exitConfirmationRequested_ = true; quitRequested_ = false;`
  - `cmd::WriteAndQuit`:
    - `exitConfirmationRequested_ = false;`
    - If `currentProjectPath_.empty()`: set `pendingQuitAfterSave_ = true;`, set `fileDialogRequest_` to `FileDialogRequest::Kind::SaveProject`, set `lastStatusMessage_ = "Opening Save Project dialog..."`, do NOT set `quitRequested_`.
    - Else: call `saveToFile(currentProjectPath_)`. If `res.ok`, set `pendingQuitAfterSave_ = false; quitRequested_ = true; lastStatusMessage_ = "Saved project: " + currentProjectPath_;`. If `!res.ok`, set `pendingQuitAfterSave_ = false; quitRequested_ = false; lastError_ = res.error; lastStatusMessage_ = res.error;`.
  - `cmd::SaveProject` when `saveToFile(c.path)` succeeds and `pendingQuitAfterSave_ == true`: clear `pendingQuitAfterSave_` and set `quitRequested_ = true`. When `saveToFile` fails: clear `pendingQuitAfterSave_`, keep `quitRequested_ = false`.

### 6. `src/ui/Theme.h`
- Add `case InputMode::ExitConfirm: return kModeCommand;` to `theme::modeColour(InputMode)`.

### 7. `src/ui/ExitConfirmOverlay.h` & `src/ui/ExitConfirmOverlay.cpp` (new overlay component)
- Mirrors `ExportProgressOverlay.h` / `HelpOverlay.h`.
- Takes `Callbacks { std::function<void(ExitConfirmAction)> onAction; }`.
- `void setViewData(const ExitConfirmModel& model);`
- Renders backdrop, modal box, header, message, shortcut hint, and 3 clickable buttons with keyboard-focus highlight.
- `mouseDown` hit-tests the three buttons and invokes `callbacks_.onAction(...)`.

### 8. `src/ui/WorkspaceComponent.h` & `src/ui/WorkspaceComponent.cpp`
- Members:
  - `ExitConfirmModel exitConfirmModel_;`
  - `ExitConfirmOverlay exitConfirmOverlay_;`
  - `std::function<void(bool isDirty, const std::string& projectPath)> onTitleStateChanged_;`
  - Cached `bool lastNotifiedDirty_ = false;` and `std::string lastNotifiedPath_;` (to invoke callback only on change).
- New public helpers:
  - `void requestQuit();` — calls `dispatchCommand(cmd::Quit{false})` (single entry point for window close and `systemRequestedQuit()`).
  - `void setOnTitleStateChangedCallback(std::function<void(bool, const std::string&)> cb);`
  - `const ExitConfirmModel& exitConfirmModel() const noexcept;`
  - `const ExitConfirmOverlay& exitConfirmOverlay() const noexcept;`
  - `ExitConfirmOverlay& exitConfirmOverlay() noexcept;`
- `handleKeyInput`:
  - Check `if (router_.mode() == InputMode::ExitConfirm)` right after `Help` (before `PathsManager` / `SamplePicker` / normal router), forwarding to `exitConfirmModel_.handleKey(key)` and `handleExitConfirmAction(...)`.
  - Note: While `ExitConfirm` is open, `F1` does not toggle Help on top of it (or closes? Keep simple: `ExitConfirm` swallows keys until resolved).
- `dispatchCommand`:
  - Instead of checking `if (std::holds_alternative<cmd::Quit>(cmd))` to quit unconditionally, check:
    - If `state_.exitConfirmationRequested()`: call `openExitConfirmModal()`.
    - Else if `state_.quitRequested()`: call `onQuitRequested_()` / `app->quit()`.
  - This handles `cmd::Quit{false}`, `cmd::Quit{true}`, and `cmd::WriteAndQuit{}` uniformly!
- `launchOsSaveProjectDialog()`:
  - In callback: if `path` is cancelled/empty, call `safeThis->state_.cancelPendingQuitAfterSave()`. If a path is selected, `safeThis->dispatchCommand(cmd::SaveProject{p.string(), false})` will complete save and (if `pendingQuitAfterSave_` was true and save succeeded) trigger `onQuitRequested_()`.
- `refreshViews()`:
  - Sync `exitConfirmOverlay_` visibility and view data when `router_.mode() == InputMode::ExitConfirm`.
  - Invoke `onTitleStateChanged_(state_.isDirty(), state_.currentProjectPath())` whenever `isDirty()` or `currentProjectPath()` changed.

### 9. `src/main.cpp`
- In `MainWindow` constructor:
  - Register `workspace->setOnTitleStateChangedCallback([this](bool dirty, const std::string& path) { updateWindowTitle(dirty, path); });`
  - Add `void updateWindowTitle(bool dirty, const std::string& path)`:
    - Base title: `"LeeOsDAW"` (or `"LeeOsDAW - " + filename` if `!path.empty()`, see open question).
    - Append `"*"` when `dirty == true`.
    - Call `setName(title)`.
- In `LeeOsDAWApplication::systemRequestedQuit()`:
  - If `mainWindow_ != nullptr && mainWindow_->workspace() != nullptr`: call `mainWindow_->workspace()->requestQuit();`
  - Else: call `quit();`

### 10. `CMakeLists.txt`
- Add `src/model/ExitConfirmModel.cpp` to `leeos_engine`.
- Add `src/ui/ExitConfirmOverlay.cpp` to `leeos_ui`.
- Add `tests/test_exit_confirmation.cpp` to `leeos_tests`.

## Thread & Ownership Boundaries

- All dirty-state tracking, `ExitConfirmModel`, `ExitConfirmOverlay`, `CommandParser`, `ModalInputRouter`, `WorkspaceComponent`, and `MainWindow` run strictly on the **UI / message thread**.
- Zero changes to `src/engine/` or the real-time audio thread. Zero locks or heap allocations introduced on the audio thread.

## Reference Patterns

Mirror these canonical exemplars from `.agents/references/golden-patterns.md`:
- Pure model state machine: `src/model/HelpModel.h` / `src/model/HelpModel.cpp` (unit test: `tests/test_help_model.cpp`)
- Modal Ex-command & router: `src/model/CommandParser.cpp:220-226`, `src/model/ModalInputRouter.h:155-205`, `src/model/ProjectCommand.h` (unit test: `tests/test_vim_router.cpp`)
- Project state & serialization: `src/model/ProjectState.h:417-422`, `src/model/ProjectState.cpp:312-455,1053-1120,4463-4495` (test: `tests/test_engine_and_state.cpp`)
- In-app overlay UI: `src/ui/ExportProgressOverlay.h`, `src/ui/HelpOverlay.h`, `src/ui/WorkspaceComponent.cpp:778-785,1245-1270,1605-1695`, `src/ui/Theme.h` (smoke test: `tests/test_ui_smoke.cpp`)

## Test Seams & Verification Plan

- **Unit tests (headless, no GUI/audio):** `tests/test_exit_confirmation.cpp`
  - `ProjectState` dirty-state transitions (init clean, mutating commands dirty, non-mutating commands clean, undo/redo dirty, structural mutators dirty, save ok clears, save fail preserves, load ok clears, load fail preserves).
  - `CommandParser` parsing for `:q`, `:quit`, `:q!`, `:quit!`, `:wq`, and invalid extra-arg forms.
  - `ProjectState` quit/write-quit flows (`:q` clean quits, `:q` dirty requests confirmation, `:q!` dirty quits, `:wq` saves & quits, `:wq` unwritable path stays open, `:wq` untitled sets `pendingQuitAfterSave_` + `SaveProject` dialog request, cancel clears pending quit).
  - `ExitConfirmModel` keyboard navigation (`Tab`, `Shift+Tab`, `h`/`l`/`j`/`k`, arrows, `Enter`, `Space`, `Esc`, `s`/`d`/`c` hotkeys) and wrap-around.
- **UI smoke test (headless JUCE component):** `tests/test_ui_smoke.cpp`
  - Verify `WorkspaceComponent::requestQuit()` opens `ExitConfirmOverlay` when dirty and invokes `onQuitCallback` immediately when clean.
  - Verify title-state callback receives `dirty == true` after mutation and `dirty == false` after save/load.
  - Verify `Save & Quit` on untitled project opens Save As via mock `IFileDialogBackend`; returning `std::nullopt` aborts quit and keeps workspace open.
- **Integration / regression / sanitizers:** Existing CI suite (`leeos_tests` + ASan/UBSan/TSan/RadSan workflows) covers compilation and regression; no RT audio files are modified.
- **Local build/test rule:** Do NOT build locally or run tests locally — CI executes them.

## Edge Cases & Early-Return Paths

1. **Untitled project + `Save & Quit` or `:wq`:** Must open Save As dialog and set `pendingQuitAfterSave_ = true`. If user cancels dialog (`std::nullopt` or empty path), clear `pendingQuitAfterSave_` and remain open. If save fails (invalid/read-only path), clear `pendingQuitAfterSave_`, report error in statusline, and remain open.
2. **Saved project + `Save & Quit` or `:wq` when disk write fails:** Must NOT quit, must NOT clear `dirty_`, and must show error in `lastError_` / statusline.
3. **Repeated close attempts while modal is already open:** Pressing window close / `:q` while `InputMode::ExitConfirm` is open keeps the modal open without stacking or crashing.
4. **PlayQwerty active when quit requested:** Closing modal or entering `ExitConfirm` should clear `heldKeys_` and send `cmd::AllNotesOff{}` so no notes stay stuck (mirrors `openHelpModal`).
5. **No-op mutations:** `deleteChannel` / `cloneChannel` / `moveChannel` returning `false` must NOT mark `dirty_ = true`. `undo()` / `redo()` returning `false` must NOT mark `dirty_ = true`.
6. **Undo transaction cancelled:** `cancelUndoTransaction()` restores snapshot and does NOT call `markDirty()`.
7. **OS quit when `mainWindow_` is null (early init/late shutdown):** `systemRequestedQuit()` falls back to `quit()`.
8. **Zero changes to `AudioEngine::processBlock`:** No RT early-return paths affected.

## Approvals & Open Questions

1. **Target base branch discrepancy:** Issue prompt specifies `main` (`6710a0c`), while this worktree (`t3/stage-1-50-exit-confirmation-prompt`) was branched from `5a7f5c8` (ahead of `6710a0c`, containing recent PRs and `preflight-audit` skill). Confirm whether Stage 2 should target `5a7f5c8` (or rebase/branch from `origin/main` once updated).
2. **Window title format:** Should the dirty title be `"LeeOsDAW*"` (app name only) or `"LeeOsDAW - <filename>*"` / `"LeeOsDAW - Untitled*"`? Proposed default: `"LeeOsDAW - <filename>*"` when saved, `"LeeOsDAW*"` when untitled (and also `"LeeOsDAW - <filename>"` when clean). Confirm preference.
3. **Undo back to saved state:** Should `isDirty()` stay `true` after `undo()` (simple boolean flag), or track a saved revision counter so undoing all edits back to the last save clears `dirty_`? Proposed default: simple boolean flag (`dirty_ = true` on `undo()`/`redo()` returning `true`; cleared only on init, load, and save) to keep implementation minimal and match the issue wording.
4. **Wireframe approval:** Confirm the `ExitConfirmOverlay` layout and default selection (`Save & Quit`) above before Stage 2 edits source code.
