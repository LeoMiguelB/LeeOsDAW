# Tasks: Capture Downbeat MIDI Notes at End of Count-In (#49)

## 1. Engine Telemetry & Pickup Window Constant

- [x] 1.1 Add `inline constexpr double kCountInPickupWindowTicks = kTicksPerSixteenth;` to `src/engine/EngineConstants.h` (or the user-approved window formula from `design.md` Approvals #1).
- [x] 1.2 Add `double countInRemainingTicks() const noexcept;` to `src/engine/TransportClock.h` and implement it in `src/engine/TransportClock.cpp` returning `0.0` when `!isInCountIn()` and `std::max(0.0, countInEndTick_ - totalTicks_)` otherwise.
- [x] 1.3 Add `std::atomic<double> countInRemainingTicks{0.0};` to `src/engine/EngineTelemetry.h` and reset it to `0.0` in `EngineTelemetry::reset()`.
- [x] 1.4 Publish `telemetry_.countInRemainingTicks.store(clock_.countInRemainingTicks(), std::memory_order_relaxed);` at all three `countInBarsRemaining` publish sites in `src/engine/AudioEngine.cpp` (`SeekToTick`, `activePlan == nullptr` early return, and end of `processBlock`).
- [x] 1.5 Add unit tests in `tests/test_clock_and_sampler.cpp` verifying `TransportClock::countInRemainingTicks()`:
  - `countInBars = 1` at start of pre-roll -> `3840.0`
  - Halfway through 1-bar pre-roll -> `~1920.0`
  - After pre-roll finishes -> `0.0`
  - After `setPlaying(false)` / `seekToTick()` / `reset()` / `setCountInBars(0)` -> `0.0`

## 2. ProjectState Pickup Capture, Note-Off Safety & Diagnostic Logging

- [x] 2.1 Update `TriggerLiveNote` handling in `src/model/ProjectState.cpp` to allow recording when `barsRem == 0 || (barsRem > 0 && remTicks <= kCountInPickupWindowTicks)`. Emit Layer 1 `Logger::instance().logInfo("midirec", ...)` on pickup captures and mid-count-in drops.
- [x] 2.2 Update `finalizeRecordedNote` and `finalizeAllRecordedNotes` in `src/model/ProjectState.cpp` so that when `countInBarsRemaining > 0 && endTick <= rec.startTick`, duration is `minTicks` instead of `patLenTicks - rec.startTick`.
- [x] 2.3 Add Layer 1 `Logger::instance().logInfo("transport", ...)` in `TogglePlay` and `TogglePause`, and `Logger::instance().logInfo("midirec", ...)` in `ToggleMidiRecording` in `src/model/ProjectState.cpp`.
- [x] 2.4 Add deterministic headless tests in `tests/test_engine_and_state.cpp`:
  - Early single note-on inside pickup window (`0 < countInRemainingTicks <= kCountInPickupWindowTicks`, `countInBarsRemaining == 1`), released at tick `480` -> recorded at `startTick == 0`, `durationTicks == 480`.
  - Multi-note chord (notes `60`, `64`, `67`) inside pickup window, released at tick `480` -> all 3 notes recorded at `startTick == 0`, `durationTicks == 480`.
  - Boundary-block hit: advance `AudioEngine::processBlock` until `countInRemainingTicks` is strictly less than one block duration while `countInBarsRemaining == 1`, trigger NoteOn, advance past boundary, release at tick `480` -> recorded at `startTick == 0`, `durationTicks == 480`.
  - Mid-count-in hit (`countInRemainingTicks > kCountInPickupWindowTicks`) -> NOT recorded into Piano Roll.
  - Staccato pickup release while `countInBarsRemaining > 0` -> finalized with `durationTicks == minTicks` (not `patLenTicks`).
  - Non-zero start position (`seekToTick(960)`) with count-in -> pickup note recorded at `startTick == 960`.
  - `activePlan() == nullptr` early-return path still updates `telemetry().countInRemainingTicks` during count-in.
  - Logger test with temp directory verifying `INFO` entries for transport transition, MIDI record toggle, pickup capture, and mid-count-in drop.

## 3. Documentation Check (All 5 Targets)

- [x] 3.1 Update `docs/wiki/Ex-Commands-Reference.md` (`:countin` section) to note the pre-downbeat MIDI pickup grace window and that earlier count-in notes remain audition-only.
- [x] 3.2 Check the remaining 4 documentation targets and update if affected (otherwise mark `N/A` with reason in PR audit):
  - `docs/index.md` — N/A (no new command or page added)
  - `docs/keywords.md` — UPDATED (lines 71, 92)
  - `docs/workflows/record-and-export.md` — UPDATED (Workflow 2)
  - `README.md` — N/A (feature/link summary unchanged)

## Workflow follow-up

- Do not build locally or run tests locally unless explicitly requested; let CI run the suite.
- Run `preflight-audit` Part 2 (Pre-PR / Pre-Merge Audit) before opening the PR.
- Archive the OpenSpec change after PR review/merge if requested.
