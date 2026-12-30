# Proposal

## Why

Channel Rack currently stores step hits in a separate `uint64_t stepMask` alongside `PianoRollClip`, creating split-brain behavior: steps render as muted non-editable pitch-60 overlays in the Piano Roll, `:clearpr` leaves step-notes behind, `v`+`d` in the Piano Roll cannot delete step-notes, and placing a note on the same tick double-triggers audio. Additionally, Ex-command execution, parse errors, and clear edits lack structured `Logger` diagnostics, and `:clearpr` is missing from the `/` Fuzzy Selector Window and Channel Rack context menu.

## What Changes

- Make `PianoRollClip` the **sole source of truth** for all channel MIDI/trigger events in a pattern (FL Studio architecture):
  - Add `bool isStepOneShot = false;` to `PianoRollNote`. Step-sequencer hits insert `PianoRollNote{startTick = step * 240, durationTicks = 240, midiNote = 60, velocity = 1.0f, isSlide = false, isStepOneShot = true}`.
  - Emit `NoteOn` only (no `NoteOff`) for `isStepOneShot == true` notes in `compileNoteSchedule` and `compilePlaylistPlan`, so drums and 808s ring out their full tail; resizing or prolonging a note clears `isStepOneShot = false` (standard `NoteOn` + `NoteOff`).
  - Mutate `ch.pianoRoll` directly in all Channel Rack step commands (`ToggleStep`, `SetStep`, `ClearStepsRange`, `PasteSteps`, `FillChannelSteps`), recomputing the derived `stepMask` projection for UI rendering and eliminating dual `stepMask` triggering in `AudioEngine` and `compilePlaylistPlan` (zero double-triggering).
  - Remove the muted pitch-60 "step-note" overlay in `PianoRollPane` so all notes are first-class editable/deletable notes; auto-switch `ChannelRackPane` between 16-step grid and Piano Roll mini-preview based on whether all notes are step-grid-compatible `C4` one-shots.
  - Persist `isStepOneShot` in `.leeos` JSON and migrate legacy v1/v2 `stepMask` bits into `isStepOneShot` notes on load without duplicating existing `(step*240, 60)` notes.
- Unify clear actions: `:clearpr [ch]` and `:fill [ch] clear` both clear `ch.pianoRoll` cleanly; expose `Clear Piano Roll (:clearpr)` in the `/` Selector Window and Channel Rack right-click menu; sync `state_.setFocusedCursorForReload(router_.cursor())` at the start of `WorkspaceComponent::dispatchCommand()`.
- Log executed Ex commands (`INFO`, `"cmd"`), Ex parse errors (`WARN`, `"cmd"`), and channel/Piano Roll clear edits (`INFO`, `"edit"`) via `Logger::instance()`.

## Capabilities

### New Capabilities

### Modified Capabilities
- `piano-roll`: Unified single-source-of-truth note storage with `isStepOneShot` one-shot semantics, first-class Piano Roll editing of step hits, `:clearpr` parity, and `"cmd"`/`"edit"` activity logging.
- `channel-rack`: Derived step-button projection over `PianoRollClip`, zero double-triggering in `AudioEngine` and Song Playlist compilation, auto step-grid vs. mini-preview switching, and legacy `.leeos` `stepMask` migration.

## Impact

- Model & Serialization: `src/model/PianoRoll.h/.cpp`, `src/model/Playlist.cpp`, `src/model/ProjectState.h/.cpp`, `src/model/ProjectSerializer.cpp`, `src/model/ModalInputRouter.cpp`
- Engine: `src/engine/AudioEngine.cpp` (standalone `PatternEvaluator` preserved for unit tests)
- UI: `src/ui/PianoRollPane.h/.cpp`, `src/ui/ChannelRackPane.h/.cpp`, `src/ui/WorkspaceComponent.cpp`
- Tests: `tests/test_engine_and_state.cpp`, `tests/test_phase3_model.cpp`, `tests/test_vim_router.cpp`, `tests/test_ui_smoke.cpp`
- Docs: `docs/wiki/{Piano-Roll,Modes-and-Keybindings,Ex-Commands-Reference,Plugins-and-Workflow}.md`, `docs/{index,keywords}.md`, `docs/workflows/{make-a-beat,write-melodies-and-slides}.md`
