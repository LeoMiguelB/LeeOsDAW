# Design

## Overview

This change eliminates the split-brain dual storage between `ChannelModel::stepMask` and `ChannelModel::pianoRoll` by making `PianoRollClip` the single source of truth for all pattern note/step events, matching FL Studio's unified step/Piano Roll architecture.

```mermaid
flowchart LR
    StepOps["Channel Rack Ops<br/>(ToggleStep, SetStep, Fill, Paste, Clear)"] --> PR["ChannelModel::pianoRoll<br/>(Single Source of Truth)"]
    PROps["Piano Roll Ops<br/>(Toggle, Drag, Resize, v+d, :clearpr)"] --> PR
    PR -->|"deriveStepMask()"| RackUI["ChannelRackPane<br/>(Step Grid or Mini-Preview)"]
    PR -->|"notes()"| PRUI["PianoRollPane<br/>(First-Class Notes Only)"]
    PR -->|"compileNoteSchedule() / compilePlaylistPlan()<br/>(isStepOneShot -> NoteOn only)"| Audio["AudioEngine (RT Thread)<br/>(Single Trigger Path, Zero Double-Trigger)"]
```

## 1. Unified `PianoRollNote` & `PianoRollClip` Helpers

- Add `bool isStepOneShot = false;` to `PianoRollNote` (`src/model/PianoRoll.h`).
- Extend `PianoRollClip::addNote(..., bool isSlide = false, bool isStepOneShot = false)` (default `false` for full backwards compatibility).
- Resizing a note (`resizeNoteAt`, `resizeRange`) clears `isStepOneShot = false` so prolonged notes emit standard `NoteOn` + `NoteOff`.
- Add pure deterministic step-projection helpers on `PianoRollClip`:
  - `bool isStepGridCompatible(int patternSteps = kMaxSteps) const noexcept`: returns `true` iff every note satisfies `isStepOneShot && !isSlide && midiNote == 60 && durationTicks == kTicksPerSixteenth && startTick >= 0 && (startTick % kTicksPerSixteenth) == 0 && (startTick / kTicksPerSixteenth) < patternSteps`.
  - `bool requiresPianoRollPreview(int patternSteps = kMaxSteps) const noexcept`: returns `!notes_.empty() && !isStepGridCompatible(patternSteps)`.
  - `uint64_t deriveStepMask(int patternSteps = kMaxSteps) const noexcept`: sets bit `s` (`0 <= s < min(patternSteps, kMaxSteps)`) whenever a `C4` (`60`) note starts at `s * kTicksPerSixteenth` (preferring step-aligned hits).
  - `bool hasStepHit(int step) const noexcept`: checks if a `(step * kTicksPerSixteenth, 60)` note exists.
  - `void setStepHit(int step, bool active)`: when `active == true`, inserts `PianoRollNote{step * 240, 240, 60, 1.0f, false, true}` if no note already exists at `(step * 240, 60)`; when `active == false`, removes all notes at `(step * 240, 60)`.
  - `bool toggleStepHit(int step)`: toggles `(step * 240, 60)` and returns the new active state.
  - `void migrateLegacyStepMask(uint64_t mask, int patternSteps = kMaxSteps)`: for each set bit `k` in `[0, min(patternSteps, kMaxSteps))`, inserts `PianoRollNote{k * 240, 240, 60, 1.0f, false, true}` only if no note already exists at `(k * 240, 60)`.
- **Schedule compilation (`compileNoteSchedule` & `compilePlaylistPlan`)**:
  - For `n.isSlide`: emit `SlideTarget` as before.
  - For `n.isStepOneShot`: emit `NoteOn` only (no `NoteOff`), preserving exact sampler one-shot tail behavior.
  - Otherwise: emit `NoteOn` + `NoteOff`.
  - Remove the separate `pat.channelSteps[chIdx]` loop from `compilePlaylistPlan` (`src/model/Playlist.cpp`) and remove the separate `stepMask` trigger loop in `AudioEngine::processBlock` (`src/engine/AudioEngine.cpp`), keeping `PatternEvaluator` intact as a standalone unit-tested class.

## 2. ProjectState, Serialization & UI Consistency

- **`ProjectState` (`src/model/ProjectState.cpp`)**:
  - `syncDerivedStepMask(int ch)` recomputes `channels_[ch].stepMask = channels_[ch].pianoRoll.deriveStepMask(patternLength_)` and mirrors it to `patterns_[activePatternIndex_].channelSteps[ch]`.
  - All step commands (`ToggleStep`, `SetStep`, `ClearStepsRange`, `PasteSteps`, `FillChannelSteps`) mutate `channels_[ch].pianoRoll`, call `syncDerivedStepMask(ch)`, and call `rebuildAndPushNoteSchedule()`.
  - Note mutations (`TogglePianoRollNote`, `DeleteNoteAtCursor`, `DeleteNotesRange`, `ResizePianoRollRange`, `ClearPianoRollChannel`, etc.) also call `syncDerivedStepMask(ch)` so `stepMask` and `stepAt()` are always 100% consistent with `pianoRoll`.
  - `ClearPianoRollChannel` (`:clearpr`) and `FillChannelSteps` with `every == 0` (`:fill clear`) both clear `ch.pianoRoll`, sync `stepMask = 0`, call `rebuildAndPushNoteSchedule()`, and log `INFO` `"edit"` via `Logger::instance()`.
- **`ProjectSerializer` (`src/model/ProjectSerializer.cpp`)**:
  - Save `isStepOneShot` on every serialized note.
  - On load, read `isStepOneShot` (default `false` when absent) and call `migrateLegacyStepMask` for both channel-level (v1) and pattern-level (v2) `stepMask` values so legacy files migrate cleanly without duplicates.
- **UI (`PianoRollPane`, `ChannelRackPane`, `WorkspaceComponent`, `ModalInputRouter`)**:
  - `PianoRollPane`: remove `stepMask_` overlay painting, header `"| Step"` fallback, and click-time `SetStep` branch; every note in `ch.pianoRoll` renders and edits uniformly.
  - `ModalInputRouter`: remove the split `readStep` fallback on Piano Roll `Enter` so `Enter` always dispatches `TogglePianoRollNote` on the unified note list.
  - `ChannelRackPane`: use `ch.pianoRoll.requiresPianoRollPreview(state.patternLength())` for `showMiniPreview` (matching `WorkspaceComponent::makeGridContext()`), and add `Clear Piano Roll (:clearpr)` to `showChannelContextMenu`.
  - `WorkspaceComponent`: call `state_.setFocusedCursorForReload(router_.cursor())` at the start of `dispatchCommand()`, and add `Clear Piano Roll (:clearpr)` to `rebuildFuzzyEntries()` / `executeFuzzyEntry()`.
  - `ModalInputRouter`: log executed Ex commands (`INFO`, `"cmd"`) and parse errors (`WARN`, `"cmd"`) via `Logger::instance()` off the audio thread.

## Unit-Test Seams & Headless Verification Boundaries

- **Pure unit seams**:
  - `PianoRollClip` single-source-of-truth helpers (`setStepHit`, `toggleStepHit`, `deriveStepMask`, `isStepGridCompatible`, `requiresPianoRollPreview`, `migrateLegacyStepMask`, `resizeNoteAt` clearing `isStepOneShot`, `compileNoteSchedule` omitting `NoteOff` for `isStepOneShot`).
  - `ProjectSerializer` v1/v2 legacy `stepMask` migration + `isStepOneShot` JSON round-trip.
  - `ModalInputRouter` `"cmd"` logging (`INFO` for valid Ex commands, `WARN` for parse errors) and `ProjectState` `"edit"` logging on `:clearpr` / `:fill clear`.
- **Headless engine & offscreen UI seams**:
  - `AudioEngine` pattern playback verifying single trigger (zero double-triggering) when step hits are played via `CompiledNoteSchedule`, plus Phase 1–3 golden null tests (`< 1e-6f`).
  - Offscreen `1280x720` `WorkspaceComponent` UI smoke test verifying step toggle -> Piano Roll edit/delete (`x`, `v`+`d`, `:clearpr`), `/` palette `Clear Piano Roll`, and Channel Rack step-grid vs. mini-preview auto-switching (zero real X11 windows).
- **Local 4-preset sanitizer verification**: `default`, `radsan`, `asan-ubsan`, `tsan` run locally by the user.
