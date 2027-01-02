# Proposal: Configurable Periodic Phantom Auto-Save (#51)

## Why

LeeOsDAW currently writes `.leeos` project files only when the user manually runs `:w` / `:save` or uses the Save Project dialog (`src/model/ProjectState.cpp:4463-4475`). Any crash, power loss, or unexpected exit discards all work since the last manual save. Users need automatic, non-destructive recovery snapshots that never overwrite their explicit project file and never interrupt workflow with startup popups.

## What Changes

- Add a pure, headless `AutoSaveController` (`src/model/AutoSaveController.h`, `src/model/AutoSaveController.cpp`) compiled into `leeos_engine` that manages:
  - Persistent user configuration (`enabled = true`, `intervalSeconds = 60`, `maxSnapshots = 10`) stored in `<configDir>/autosave.json` alongside `paths.json`.
  - Deterministic timer scheduling via an injectable clock seam (no sleeps required in tests).
  - Dirty-gated snapshot triggers using a monotonic revision counter on `ProjectState`.
  - Automatic deferral while audio recording (`isRecording()`) or offline export (`isExporting()`) is active.
  - Rolling timestamped `.leeos` snapshots written atomically into `<configDir>/autosaves/` for both saved and untitled projects, never modifying `currentProjectPath_`.
  - Bounded retention pruning (default cap: 10 oldest-first `.leeos` files removed beyond the cap).
  - Snapshot listing (newest-first) and explicit recovery loading.
- Integrate `AutoSaveController` into `ProjectState` (`pollAutoSave()`, `configureAutoSave()`, revision tracking, and command handlers) without touching any real-time audio engine files.
- Add Ex-commands parsed by `CommandParser`:
  - `:autosave` / `:autosave status`
  - `:autosave on` / `:autosave off`
  - `:autosave interval <seconds>`
  - `:autosave list`
  - `:autosave recover [index]`
- Wire `configDir / "autosave.json"` and `configDir / "autosaves"` in `src/main.cpp` and call `state_.pollAutoSave()` in `WorkspaceComponent::timerCallback()` on the message thread (strictly off the RT audio thread).
- Add no startup crash-recovery modal dialogs or popups.
- Add comprehensive headless Catch2 tests (`tests/test_autosave.cpp`) and update all five documentation targets (`docs/wiki/`, `docs/index.md`, `docs/keywords.md`, `docs/workflows/`, `README.md`).

## Out of Scope

- Startup crash-recovery modal dialogs or popup prompts.
- Overwriting the user's active `.leeos` project file in place.
- Exit confirmation prompt and unsaved-changes quit guard (tracked separately in sibling issue #50).
- Changes to the real-time audio thread (`src/engine/`).

## Capabilities

### New Capabilities

- `periodic-phantom-autosave`: Non-destructive, configurable, dirty-gated periodic auto-saving of `.leeos` snapshots into `<configDir>/autosaves/`, with bounded rolling retention, recording/export deferral, persistent config, and Ex-command management/recovery.

### Modified Capabilities

None.
