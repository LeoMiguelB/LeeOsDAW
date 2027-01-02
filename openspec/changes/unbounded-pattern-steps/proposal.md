# Proposal: Unbounded Pattern Length (Remove 64-Step Cap)

## Why
Pattern length is currently hard-capped at `kMaxSteps = 64` across `TransportClock`, `CommandParser`, `ProjectState`, `PianoRollClip`, `Playlist`, and `ProjectSerializer`. Users cannot create, edit, save, load, or play patterns longer than 64 steps (4 bars of 16th notes).

Meanwhile, the engine and playlist already use `PianoRollClip` as the single source of truth for note playback via compiled `NoteSchedule` events, so the 64-bit `stepMask` (`uint64_t`) is only a legacy projection for steps `0..63`.

## What Changes
- Remove the `kMaxSteps` upper-bound clamp on pattern length (`>= 1`) in `TransportClock`, `CommandParser` (`:steps` and `:fill`), `ProjectState`, `Playlist`, `ProjectSerializer`, and `PianoRollClip` step-hit helpers (`hasStepHit`, `setStepHit`, `toggleStepHit`, `isStepGridCompatible`).
- Make `ProjectState::stepAt(ch, step)` read from `PianoRollClip::hasStepHit(step)` directly so steps at index `>= 64` are accurately observed without touching the 64-bit `stepMask`.
- Keep `kMaxSteps = 64` strictly as the width of the legacy 64-bit `uint64_t stepMask` projection (`deriveStepMask`, `migrateLegacyStepMask`, `PatternEvaluator`), preventing undefined shift behaviour on `uint64_t` while keeping legacy `.leeos` v1/v2 migration intact.
- Update `:steps` usage/error messages and `:fill` validation message to reflect unbounded lengths (`>= 1` / `>= 0`).
- Update both `docs/wiki/` and task-based docs (`docs/index.md`, `docs/keywords.md`, `docs/workflows/`).
- Add automated unit/integration tests covering pattern lengths beyond 64 steps (e.g., 128 steps), step editing at index `>= 64`, serialization round-trip, and `TransportClock` / `NoteSchedule` evaluation.

## Out of Scope
- Changing the default 16-step pattern length.
- Removing the legacy `uint64_t stepMask` field from `.leeos` serialization (needed for v1/v2 backward compatibility).
- UI horizontal scrolling/zoom redesign beyond ensuring long patterns are stored, evaluated, and rendered consistently.
