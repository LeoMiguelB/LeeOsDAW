# Proposal

## Why

`:countin <0-8>` parses and stores `metronomeCountInBars_` in `ProjectState`,
but nothing consumes it: playback and recording start immediately at the
transport start position with no pre-roll bars to get oriented. The transport
clock has no pre-roll concept, and the engine has no way to know a count-in is
configured.

## What Changes

1. **Count-in pre-roll in `TransportClock`** (`src/engine/TransportClock.{h,cpp}`):
   - `setCountInBars(int)` stores the configured bars (clamped 0–8). It is the
     *effective* value: 0 when the metronome is off or count-in is disabled.
   - When playback transitions stopped/paused → playing with count-in bars
     > 0, the clock origin shifts back by `bars * kTicksPerBar` ticks from the
     current start position (the tick playback will begin at — 0 after a
     stop-rewind, or a seek target). `countInEndTick()` records that start
     position; while `totalTicks() < countInEndTick()` the clock is in
     count-in (`isInCountIn()`), advancing normally and emitting step-crossing
     events on every beat so the metronome click path (#11) renders one click
     per beat during pre-roll, accented on the bar by #11's normal rule.
   - Pause, stop-rewind, seek, and count-in disable all cancel pre-roll
     cleanly (see Design). Changing count-in bars mid-pre-roll restarts the
     pre-roll at the new length from the same start position.

2. **Engine gating** (`src/engine/AudioEngine.cpp`):
   - New `AudioCommandType::SetCountInBars` (`intValue` = bars) forwards the
     effective count-in to the clock.
   - While in count-in, the engine suppresses Pattern-mode schedule events,
     Song-mode note events, automation evaluation, and Playlist audio-clip
     rendering for ticks before `countInEndTick()`, and suppresses live-MIDI
     voice triggering before the pre-roll end offset within a chunk. Events
     at or after `countInEndTick()` fire at their normal sample offsets, so
     the first pattern/song event lands exactly on the transport start
     position, in sync, for any pattern/song length.
   - Audio recording input capture (`processBlockWithInput`) is trimmed:
     samples before the pre-roll end are not pushed to `AudioRecorder`.

3. **Command-layer forwarding** (`src/model/ProjectState.cpp`):
   - `ToggleMetronome` / `SetMetronomeEnabled` / `SetMetronomeCountIn` push
     the effective count-in (`metronomeEnabled_ ? bars : 0`) to the engine.
   - `TogglePlay` / `TogglePause` (starting) re-push the effective count-in
     before `SetTransportPlaying`, so the engine state is never stale.
   - Live-MIDI recording capture is skipped while telemetry reports a
     running count-in, so pre-roll playing is not recorded into a take.

4. **Telemetry**: `EngineTelemetry::countInBarsRemaining` (atomic int,
   ceil of remaining pre-roll bars, 0 when not counting in), updated on
   every `processBlock` exit path. Cheap statusline indication consumes this
   seam when available; no new RT allocations or locks.

5. **Documentation**: `docs/wiki/Ex-Commands-Reference.md` `:countin` (and
   `:metronome`) sections describe actual behaviour; task-based docs
   (`docs/index.md`, `docs/keywords.md`, `docs/workflows/`) checked for a
   matching update.

## Simplification decision (user, 2027-01-01)

Count-in hits on **every beat only**: during the N pre-roll bars, one click
per beat (4 per bar at 4/4) via the existing #11 metronome mechanism.
Downbeat accent via #11's normal rule is fine; no separate count-in accent
pattern, no subdivision clicks, no special first-beat treatment. Scope stays
minimal: pre-roll gates pattern/song voices and recording capture, the clock
advances, then playback starts in sync at the start position.

## Dependency on #11 (blocked-by)

The basic click — `SetMetronomeEnabled` command forwarding, the engine
metronome flag, and beat-click rendering from `StepCrossingEvent`s in
`AudioEngine::processBlock` — is prerequisite #11 and is **not** duplicated
here. This change composes with #11: during pre-roll the clock keeps
advancing and emitting beat step-crossing events, so #11's rendering produces
exactly one click per beat with bar accents for free. Until #11 merges,
pre-roll output is silent (pattern voices gated, no clicks); after #11
merges, pre-roll is audible clicks followed by the pattern. This PR must be
marked blocked-by #11; if #11 lands first, rebase/stacked-branch onto it and
resolve the expected `AudioTypes.h` / `AudioEngine.cpp` touch-point overlap.

## Capabilities

### Modified Capabilities
- `audio-engine`: Transport start honours a configured count-in: pre-roll
  bars advance the clock and emit beat step-crossing events (clicks via #11)
  while pattern/song voices, automation, audio clips, live MIDI triggering,
  and recording capture are gated until the pre-roll elapses; playback then
  starts in sync at the transport start position.
- `live-recording-and-export`: Audio and live-MIDI recording capture exclude
  the count-in pre-roll period.

## Impact

- **Engine (`src/engine/`)**: `TransportClock.{h,cpp}` (pre-roll origin shift,
  cancel/restart, negative-step wrapping, count-in accessors),
  `AudioTypes.h` (`SetCountInBars`), `AudioEngine.{h,cpp}` (command case,
  per-event gating at `countInEndTick()`, recorder input trim, telemetry),
  `EngineTelemetry.h` (`countInBarsRemaining`).
- **Model (`src/model/`)**: `ProjectState.cpp` effective-count-in forwarding
  from metronome/count-in handlers and transport-start paths; live-MIDI
  recording gate.
- **Tests (`tests/`)**: `TransportClock` count-in unit tests
  (`test_clock_and_sampler.cpp`); headless `AudioEngine` gating + recording
  tests (`test_piano_roll_and_fx_engine.cpp` / recording suite).
- **Docs (`docs/wiki/`, `docs/`)**: `:countin` / `:metronome` behaviour in
  `Ex-Commands-Reference.md` plus task-based docs parity check.
- **Out of scope**: the click itself (#11), offline-export count-in offset,
  metronome gain UI, subdivisions, time signatures beyond 4/4.
