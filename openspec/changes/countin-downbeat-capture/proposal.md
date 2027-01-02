# Proposal: Capture Downbeat MIDI Notes at End of Count-In (#49)

## Why

When recording live MIDI in PLAY mode with metronome count-in enabled (`:metronome`, `:countin 1`), chords played right on the beat-1 downbeat as count-in finishes are frequently dropped while subsequent chords record normally. The live recording guard in `ProjectState` enforces a hard `countInBarsRemaining == 0` check, and `AudioEngine` only updates `countInBarsRemaining` telemetry at the end of each audio callback block. Any note-on played slightly early (normal human anticipation) or during the count-in-to-playback boundary block is auditioned live but silently dropped before quantization can snap it to tick `0`.

## What Changes

- **Telemetry exposure for remaining count-in ticks**: Add `TransportClock::countInRemainingTicks()` and a lock-free `std::atomic<double> countInRemainingTicks` field to `EngineTelemetry`, published on every existing telemetry publish site in `AudioEngine` (including the `activePlan == nullptr` early-return path and `SeekToTick` handler).
- **Bounded pre-downbeat pickup window for live MIDI recording**: Define a bounded pickup grace window constant (`kCountInPickupWindowTicks`, proposed default `240` ticks / 1 sixteenth note = 125 ms at 120 BPM — pending confirmation in `design.md`). When `midiRecording_ && isPlaying_` and count-in is active, accept `TriggerLiveNote` NoteOns whose `countInRemainingTicks <= kCountInPickupWindowTicks` (snapped to the count-in end tick wrapped to pattern length, i.e., tick `0` when starting from bar 1). Notes triggered earlier in count-in remain audition-only and are not recorded.
- **Boundary-block coverage**: Because `countInRemainingTicks` shrinks monotonically to `0.0` at the end of count-in, any note arriving during the final boundary block (before telemetry flips `countInBarsRemaining` from `1` to `0`) falls well inside the pickup window and is captured cleanly.
- **Staccato pickup note-off safety**: Update `ProjectState::finalizeRecordedNote` and `finalizeAllRecordedNotes` so a note captured during the pickup window and released while count-in is still active (`countInBarsRemaining > 0`, `endTick <= rec.startTick`) receives minimum duration `minTicks` instead of wrapping to `patLenTicks - rec.startTick` (which would create a full-bar stuck note).
- **Non-RT diagnostic logging**: Emit Layer 1 `Logger::instance().logInfo(...)` entries on the message thread for transport play/stop/pause/resume transitions (`"transport"` category), MIDI record toggle (`"midirec"` category), and count-in pickup capture / mid-count-in drop decisions (`"midirec"` category). No locks, allocations, or per-block log emissions on the real-time audio thread.
- **Documentation & tests**: Add deterministic headless unit/integration tests covering pickup-window capture, multi-note chords, boundary-block hits, mid-count-in rejection, staccato pickup note-off, non-zero start position, and logging behavior. Check all five documentation targets for user-facing wording around count-in recording.

## Capabilities

### New Capabilities

None.

### Modified Capabilities

- `live-recording-and-export`: Add live MIDI recording count-in downbeat pickup-window capture, clean note-off finalization (including staccato release during pre-roll), mid-count-in exclusion, and non-RT diagnostic logging requirements.

## Impact

- **Engine (RT-safe, lock-free)**:
  - `src/engine/EngineConstants.h` (proposed `kCountInPickupWindowTicks` constant)
  - `src/engine/TransportClock.h`, `src/engine/TransportClock.cpp` (`countInRemainingTicks()`)
  - `src/engine/EngineTelemetry.h` (`std::atomic<double> countInRemainingTicks{0.0}`)
  - `src/engine/AudioEngine.cpp` (publish `countInRemainingTicks` in all 3 telemetry publish sites)
- **Model (message thread)**:
  - `src/model/ProjectState.cpp` (`TogglePlay`, `TogglePause`, `ToggleMidiRecording`, `TriggerLiveNote`, `finalizeRecordedNote`, `finalizeAllRecordedNotes`)
- **Tests**:
  - `tests/test_clock_and_sampler.cpp` (`TransportClock::countInRemainingTicks()` unit tests)
  - `tests/test_engine_and_state.cpp` (downbeat pickup, chord capture, boundary block, mid-count-in drop, staccato pickup release, diagnostic log verification)
- **Docs**:
  - `docs/wiki/Ex-Commands-Reference.md` (`:countin` section)
  - Check `docs/index.md`, `docs/keywords.md`, `docs/workflows/record-and-export.md`, `README.md`
- **Out of scope**:
  - Hardware MIDI controller recording routing (`DeviceController` / `midiQueue_` -> `ProjectState`)
  - Metronome click synthesis changes
  - Audio-input recording pre-roll trimming (`AudioEngine::processBlockWithInput`)
  - Performance/latency telemetry dashboard (#10)
  - Layer 2 RT event additions unless explicitly requested
