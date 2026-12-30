# Tasks

## 1. Unified `PianoRollClip` Single Source of Truth & Audio Compilation
- [x] 1.1 Add `bool isStepOneShot = false;` to `PianoRollNote`, clear `isStepOneShot` on note resize, add step-projection/migration helpers (`setStepHit`, `toggleStepHit`, `deriveStepMask`, `isStepGridCompatible`, `requiresPianoRollPreview`, `migrateLegacyStepMask`), and emit `NoteOn`-only for `isStepOneShot` notes in `compileNoteSchedule` (`src/model/PianoRoll.h/.cpp`) and `compilePlaylistPlan` (`src/model/Playlist.cpp`)
- [x] 1.2 Update `AudioEngine::processBlock` (`src/engine/AudioEngine.cpp`) to remove dual `stepMask` triggering in Pattern mode (keeping standalone `PatternEvaluator` intact) and update `ProjectState` (`src/model/ProjectState.h/.cpp`) so all step/note commands mutate `pianoRoll`, sync derived `stepMask`, and call `rebuildAndPushNoteSchedule()`
- [x] 1.3 Update `ProjectSerializer` (`src/model/ProjectSerializer.cpp`) to persist `isStepOneShot` and migrate legacy v1/v2 `stepMask` bits into `isStepOneShot` notes without duplicating `(step * 240, 60)`

## 2. UI Unification, Clear Parity & Ex-Command Activity Logging
- [x] 2.1 Remove the muted pitch-60 step-note overlay from `PianoRollPane` (`src/ui/PianoRollPane.h/.cpp`) and `ModalInputRouter` (`src/model/ModalInputRouter.cpp`), and update `ChannelRackPane` (`src/ui/ChannelRackPane.h/.cpp`) + `WorkspaceComponent::makeGridContext` to switch between 16-step grid and mini-preview using `requiresPianoRollPreview()`
- [x] 2.2 Unify `:clearpr` and `:fill clear`, add `Clear Piano Roll (:clearpr)` to the `/` Selector Window (`src/ui/WorkspaceComponent.cpp`) and Channel Rack right-click menu (`src/ui/ChannelRackPane.cpp`), call `state_.setFocusedCursorForReload(router_.cursor())` at the start of `WorkspaceComponent::dispatchCommand()`, and log Ex commands (`INFO`, `"cmd"`), parse errors (`WARN`, `"cmd"`), and clear edits (`INFO`, `"edit"`) via `Logger`

## 3. Unit, Integration & Offscreen UI Smoke Tests (Authoring)
- [x] 3.1 Update existing tests and add unit/integration tests for unified step <-> Piano Roll parity, zero double-triggering, `.leeos` v1/v2 `stepMask` migration + `isStepOneShot` round-trip, and `Logger` `"cmd"`/`"edit"` output in `tests/test_engine_and_state.cpp`, `tests/test_phase3_model.cpp`, and `tests/test_vim_router.cpp`
- [x] 3.2 Update/add offscreen `1280x720` UI smoke tests (zero real X11 windows) covering step-to-PR editing, `:clearpr` / `/` palette parity, and step-grid vs. mini-preview switching in `tests/test_ui_smoke.cpp`

## 4. Documentation (Both Sets, Mermaid Only, Zero ASCII Art)
- [x] 4.1 Update `docs/wiki/Piano-Roll.md`, `docs/wiki/Modes-and-Keybindings.md`, `docs/wiki/Ex-Commands-Reference.md`, and `docs/wiki/Plugins-and-Workflow.md`
- [x] 4.2 Update `docs/index.md`, `docs/keywords.md`, `docs/workflows/make-a-beat.md`, and `docs/workflows/write-melodies-and-slides.md`, and verify all relative markdown links resolve with zero broken links

## 5. Local Build & 4-Preset Sanitizer Verification (User Local Run)
- [ ] 5.1 Run local 4-preset CMake sanitizer matrix (`default`, `radsan`, `asan-ubsan`, `tsan`), confirm Phase 1–3 golden null tests `< 1e-6f` and soak tests pass
