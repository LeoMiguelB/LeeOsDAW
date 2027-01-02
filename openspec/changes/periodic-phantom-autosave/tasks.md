# Tasks: Configurable Periodic Phantom Auto-Save (#51)

> **Gate:** Do NOT begin implementation until the user approves `design.md` and resolves all items in **Approvals & Open Questions**. Do NOT build or run tests locally unless explicitly requested — write the tests and let CI run them.

## 1. Pure Auto-Save Controller & Config Persistence

- [x] 1.1 Create `src/model/AutoSaveController.h` and `src/model/AutoSaveController.cpp` implementing `AutoSaveConfig`, `AutoSaveEntry`, `AutoSaveTickResult`, JSON persistence (`autosave.json`), injectable monotonic clock seam, `sanitizeProjectStem()`, `formatUtcTimestamp()`, collision-safe `makeSnapshotPath()`, `listSnapshots()` (newest-first), and `pruneOldSnapshots()` (oldest-first beyond `maxSnapshots`).
- [x] 1.2 Add `src/model/AutoSaveController.cpp` to `leeos_engine` in `CMakeLists.txt`.

## 2. Commands & Ex-Command Parsing

- [x] 2.1 Add `cmd::SetAutoSaveEnabled`, `cmd::SetAutoSaveInterval`, `cmd::ShowAutoSaveStatus`, `cmd::ListAutoSaves`, and `cmd::RecoverAutoSave` to `src/model/ProjectCommand.h` and the `ProjectCommand` variant.
- [x] 2.2 Add `:autosave [on|off|interval <sec>|status|list|recover [index]]` parsing and validation in `src/model/CommandParser.cpp`.

## 3. ProjectState Integration

- [x] 3.1 Add `autoSave_`, `stateRevision_`, `lastAutoSavedRevision_`, `configureAutoSave()`, `pollAutoSave()`, `writeAutoSaveSnapshot()`, and `isDirtySinceAutoSave()` to `src/model/ProjectState.h` and `src/model/ProjectState.cpp`.
- [x] 3.2 Mark the new auto-save commands non-undoable in `ProjectState::isUndoableCommand()`, bump `stateRevision_` on project mutations (undoable commands, `undo()`, `redo()`, pattern/channel mutations, `stopRecordingAndImportClip()`), and handle all five `cmd::*AutoSave*` variants in `ProjectState::applyCommand()`.
- [x] 3.3 Reset `lastAutoSavedRevision_` on `loadFromFile()` (and `saveToFile()` per approved Q2) and apply approved `currentProjectPath_` behavior on `:autosave recover` (per approved Q1). Verify `writeAutoSaveSnapshot()` never modifies `currentProjectPath_` and defers when `isRecording() || isExporting()`.

## 4. App & Message-Thread Timer Wiring

- [x] 4.1 Initialize `state_.configureAutoSave(configDir / "autosave.json", configDir / "autosaves")` in `src/main.cpp` alongside `paths.json`.
- [x] 4.2 Call `state_.pollAutoSave()` in `WorkspaceComponent::timerCallback()` (`src/ui/WorkspaceComponent.cpp`) strictly on the message thread. Confirm no startup recovery modal dialog is added.

## 5. Automated Headless Verification

- [x] 5.1 Create `tests/test_autosave.cpp` and register it in `CMakeLists.txt` (`leeos_tests`). Cover:
  - Default config (`enabled=true`, `intervalSeconds=60`, `maxSnapshots=10`) and `autosave.json` round-trip / corrupt-file fallback.
  - Injectable clock seam: `NotDue`, `Due`, `Disabled`, `Clean`, `DeferredBusy`.
  - Saved-project and untitled-project snapshot naming, collision suffixing, and valid `ProjectSerializer::loadFromFile()` round-trip.
  - `currentProjectPath_` remains unmodified after phantom auto-save.
  - Dirty-gating skips redundant writes when no changes occurred since last snapshot.
  - Deferral while `isRecording()` or `isExporting()` is true, resuming when cleared.
  - Rolling retention prunes oldest `.leeos` snapshots beyond cap (default 10) and ignores non-`.leeos` files.
  - `:autosave on`, `:autosave off`, `:autosave interval <sec>` (including invalid values), `:autosave status`, `:autosave list`, and `:autosave recover [index]` (including out-of-range/empty dir), plus config persistence across fresh `ProjectState`.
  - No startup recovery popup request emitted on initialization when autosave files exist.

## 6. Documentation (All 5 Targets)

- [x] 6.1 Update `docs/wiki/Ex-Commands-Reference.md` with `:autosave` subcommands, config/storage paths, and a Mermaid workflow diagram.
- [x] 6.2 Update `docs/index.md` to mention auto-save and recovery in the workspace/save row.
- [x] 6.3 Update `docs/keywords.md` with `autosave` / `recover` / `backup` keyword entries.
- [x] 6.4 Update `docs/workflows/navigate-and-customize.md` with auto-save configuration and recovery steps.
- [x] 6.5 Update `README.md` Ex-commands summary list to include `:autosave` (or mark N/A with reason if summary intentionally omits it).
