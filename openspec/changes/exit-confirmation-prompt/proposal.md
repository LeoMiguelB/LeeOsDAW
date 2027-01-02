# Proposal: Exit Confirmation Prompt for Unsaved Project Changes

**Issue:** #50 (`feat` / `ui`)
**Related:** #51 (periodic auto-save / snapshot recovery — out of scope)

## Why

Exiting LeeOsDAW currently closes the application immediately with no unsaved-changes check or confirmation prompt:

- `src/main.cpp:105` — `workspace->setOnQuitCallback` invokes `quit()` directly.
- `src/main.cpp:124-127` — `MainWindow::closeButtonPressed()` delegates directly to `systemRequestedQuit()`.
- `src/main.cpp:269-272` — `LeeOsDAWApplication::systemRequestedQuit()` calls `quit()` unconditionally.
- `src/ui/WorkspaceComponent.cpp:778-783` — `cmd::Quit` triggers `onQuitRequested_()` / `app->quit()` immediately.
- `src/model/CommandParser.cpp:220-226` — `:q` / `:quit` has no `:q!` or `:wq` support.
- `src/model/ProjectState.h:184,417-422` — `currentProjectPath_` and `undoStack_` exist without dirty-state tracking.

As a result, any unsaved edits are silently discarded when closing the window, quitting via the OS, or running `:q` / `:quit`.

## What Changes

1. **Dirty-state tracking in `ProjectState`:** Track whether the current project has unsaved modifications (`isDirty()`), clean on init, cleared on successful load and save, and marked dirty on project mutations (undoable commands, undo/redo, structural mutators, and direct plugin/mixer/recording mutators).
2. **Unsaved indicator (`*`):** Display `*` in the window title (and optionally in the header; see open question in `design.md`) whenever `ProjectState::isDirty()` is `true`, removing it on successful save or load.
3. **Unified quit guard across all exit paths:** Route `:q` / `:quit`, window close button, and `systemRequestedQuit()` through the same dirty-check flow. Clean projects exit immediately without prompting; dirty projects open the in-app exit confirmation modal.
4. **Pure headless `ExitConfirmModel` + keyboard-accessible `ExitConfirmOverlay`:** Present three actions — **Save & Quit**, **Discard & Quit**, and **Cancel** — with full keyboard and mouse navigation, using `InputMode::ExitConfirm`.
5. **Vim-style Ex-commands `:q!` / `:quit!` and `:wq`:**
   - `:q!` / `:quit!` force-quits immediately without prompting, even when dirty.
   - `:wq` saves to `currentProjectPath_` (or opens Save As when untitled) and quits only if the save succeeds.
6. **Documentation:** Update both `docs/wiki/` and task-based docs (`docs/index.md`, `docs/keywords.md`, `docs/workflows/`), plus `README.md` command list links.

## Non-Goals (Out of Scope)

- Prompting for confirmation when the project has no unsaved changes.
- Periodic auto-save and crash/snapshot recovery (tracked separately in #51).
- Unsaved-changes guard on `:e` / `:open` (not requested in #50; noted as an open question only if desired later).
