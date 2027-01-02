# Design: Unbounded Pattern Length

## Approach
`PianoRollClip` and the compiled `NoteSchedule` already support arbitrary `startTick` (`int64_t`) values without a 64-step limit. The 64-step limit exists solely because `kMaxSteps = 64` was applied as a clamp across model, clock, parser, serializer, and playlist layers.

```mermaid
flowchart LR
    Cmd[":steps 128 / ToggleStep(ch, 80)"] --> PS["ProjectState (patternLength >= 1)"]
    PS --> PR["PianoRollClip (notes at tick = step * 240)"]
    PR --> NS["Compiled NoteSchedule (int64_t ticks)"]
    NS --> AE["AudioEngine (RT-safe playback)"]
    PR --> SM["Legacy uint64_t stepMask (bits 0..63 only)"]
```

### Layer Changes
1. **Engine (`TransportClock`, `PatternEvaluator`)**
   - `TransportClock::setPatternSteps(int steps)` clamps to `std::max(1, steps)`.
   - `PatternEvaluator::evaluateStepCrossings` continues guarding `ev.stepIndex < 0 || ev.stepIndex >= kMaxSteps` since it shifts `uint64_t{1} << ev.stepIndex`. Playback of steps `>= 64` happens through `NoteSchedule` (no RT allocation, no lock).
2. **Model (`CommandParser`, `PianoRoll`, `ProjectState`, `Playlist`, `ProjectSerializer`)**
   - `CommandParser`: `:steps <n>` accepts any integer `>= 1` (error: `"Steps must be an integer >= 1"`, usage: `"Usage: :steps <n>"`). `:fill` accepts `every >= 0` (error: `"Fill interval (every) must be >= 0 (0 = clear)"`).
   - `PianoRollClip`: `hasStepHit`, `setStepHit`, `toggleStepHit` drop the `step >= kMaxSteps` rejection. `isStepGridCompatible` uses `std::max(1, patternSteps)`. `deriveStepMask` and `migrateLegacyStepMask` keep clamping to `[1, kMaxSteps]` because they operate on `uint64_t`.
   - `ProjectState`:
     - `stepAt(ch, step)` delegates to `channels_[ch].pianoRoll.hasStepHit(step)`.
     - `ToggleStep`, `SetStep` drop `c.step >= kMaxSteps`.
     - `ClearStepsRange` removes `kMaxSteps - 1` upper clamp.
     - `FillSteps` drops `std::min(c.every, kMaxSteps)`.
     - `SetPatternLength`, `syncChannelsFromActivePattern`, and `restoreSnapshot` use `std::max(1, ...)`.
   - `Playlist::compile`: uses `std::max(1, pat.lengthSteps)`.
   - `ProjectSerializer::load`: uses `std::max(1, ...)` for `patternLength` and per-pattern `lengthSteps`.

## Test Seams & Verification Plan
- Unit tests in `tests/test_engine_and_state.cpp` (or existing suites):
  - `:steps 128` parses and updates `ProjectState::patternLength()` to `128`.
  - Toggling/setting steps at index `64` and `127` works and `stepAt(0, 64)` / `stepAt(0, 127)` returns `true`.
  - `compileNoteSchedule` includes notes at step `64` and `127` with `patternLengthTicks == 128 * 240`.
  - `ProjectSerializer` save/load round-trips `patternLength = 128` and notes at step `>= 64`.
  - `TransportClock::setPatternSteps(128)` stores `128` and wraps at step `128`.
  - Default 16-step behavior remains unchanged.
- Do not run tests locally; CI runs the test suite.
