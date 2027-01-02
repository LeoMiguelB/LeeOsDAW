# Tasks: Unbounded Pattern Length

## 1. Engine & Model
- [ ] 1.1 Update `TransportClock::setPatternSteps` to clamp to `>= 1` instead of `kMaxSteps`.
- [ ] 1.2 Update `CommandParser` `:steps` and `:fill` validation and usage/error messages.
- [ ] 1.3 Update `PianoRollClip` (`hasStepHit`, `setStepHit`, `toggleStepHit`, `isStepGridCompatible`) to remove the 64-step upper bound while keeping `deriveStepMask`/`migrateLegacyStepMask` safe for `uint64_t`.
- [ ] 1.4 Update `ProjectState` (`stepAt`, `ToggleStep`, `SetStep`, `ClearStepsRange`, `FillSteps`, `SetPatternLength`, `syncChannelsFromActivePattern`, `restoreSnapshot`), `Playlist`, and `ProjectSerializer` to remove the `kMaxSteps` clamp on pattern length and step indices.

## 2. Verification (Written for CI)
- [ ] 2.1 Add unit/integration tests for `:steps 128`, `stepAt(ch, 64/127)`, `compileNoteSchedule`, `TransportClock::setPatternSteps(128)`, and `ProjectSerializer` round-trip.

## 3. Documentation
- [ ] 3.1 Update `docs/wiki/` and task-based docs (`docs/index.md`, `docs/keywords.md`, `docs/workflows/`) describing `:steps` and pattern length.
