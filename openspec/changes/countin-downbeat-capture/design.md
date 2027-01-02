# Design: Capture Downbeat MIDI Notes at End of Count-In (#49)

## Context & Root Cause

Live MIDI recording in `src/model/ProjectState.cpp:1021-1037` rejects any `TriggerLiveNote` NoteOn whenever `engine_.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) != 0`. Meanwhile:

1. `TransportClock::countInBarsRemaining()` (`src/engine/TransportClock.cpp:72-83`) stays `>= 1` until `totalTicks_ >= countInEndTick_`.
2. `AudioEngine::processBlock` publishes `telemetry_.countInBarsRemaining` only at the end of the callback (`src/engine/AudioEngine.cpp:414` on the `activePlan == nullptr` path and `src/engine/AudioEngine.cpp:815` on the active-plan path).
3. `EngineTelemetry` (`src/engine/EngineTelemetry.h`) publishes `playheadTick` (clamped to `countInEndTick_` during count-in), `songTick` (unwrapped `totalTicks_`), and `countInBarsRemaining`, but does not expose how many ticks remain until count-in finishes.

As a result, chords played slightly early (normal human downbeat anticipation) or during the final audio block before `countInBarsRemaining` flips `1 -> 0` are still sent via `AudioCommand::TriggerLiveNote` (so the user hears them live) but are silently dropped before quantization can snap them to tick `0`.

## Architecture & Data Flow

```mermaid
sequenceDiagram
    participant UI as ProjectState (Message Thread)
    participant Eng as AudioEngine (RT Thread)
    participant Clk as TransportClock
    participant Tel as EngineTelemetry (Lock-Free Atomics)
    participant Log as Logger Layer 1 (Message Thread)

    Eng->>Clk: advanceBlock(numSamples)
    Clk-->>Eng: countInBarsRemaining(), countInRemainingTicks()
    Eng->>Tel: store countInBarsRemaining & countInRemainingTicks (relaxed)
    Note over UI,Tel: Zero locks, zero heap allocs on RT thread
    UI->>Tel: load countInBarsRemaining & countInRemainingTicks (relaxed)
    alt barsRemaining == 0
        UI->>UI: Record at quantized currentPatternTickForRecording()
    else barsRemaining > 0 && remainingTicks <= kCountInPickupWindowTicks
        UI->>UI: Record at quantized start tick (0 from bar 1)
        UI->>Log: logInfo("midirec", "Count-in pickup capture ...")
    else barsRemaining > 0 && remainingTicks > kCountInPickupWindowTicks
        UI->>UI: Audition only (do not record)
        UI->>Log: logInfo("midirec", "Count-in drop (outside pickup window) ...")
    end
```

## Exact Target Files & Signatures

### 1. `src/engine/EngineConstants.h`
Add a single constant:
```cpp
// Pre-downbeat grace window (in ticks) during which live MIDI NoteOns at the
// end of count-in are captured and snapped to the playback start tick instead
// of dropped. 240 ticks = 1 sixteenth note (125 ms at 120 BPM).
inline constexpr double kCountInPickupWindowTicks = kTicksPerSixteenth;
```
*(See `Approvals & Open Questions` below for confirmation of fixed-ticks vs ms-based window size.)*

### 2. `src/engine/TransportClock.h` / `src/engine/TransportClock.cpp`
Add one pure `const noexcept` accessor:
```cpp
// Remaining pre-roll ticks until count-in ends (0.0 when not in count-in).
double countInRemainingTicks() const noexcept;
```
Implementation:
```cpp
double TransportClock::countInRemainingTicks() const noexcept
{
    if (!isInCountIn())
        return 0.0;
    return std::max(0.0, countInEndTick_ - totalTicks_);
}
```

### 3. `src/engine/EngineTelemetry.h`
Add one lock-free atomic field (already covered by `static_assert(std::atomic<double>::is_always_lock_free)`):
```cpp
std::atomic<double> countInRemainingTicks{0.0};
```
Reset it to `0.0` in `EngineTelemetry::reset()`.

### 4. `src/engine/AudioEngine.cpp`
Store `telemetry_.countInRemainingTicks.store(clock_.countInRemainingTicks(), std::memory_order_relaxed);` immediately alongside every existing `telemetry_.countInBarsRemaining.store(...)`:
- `SeekToTick` handler (`src/engine/AudioEngine.cpp:347`)
- `activePlan == nullptr` early-return path (`src/engine/AudioEngine.cpp:414`)
- Normal end of `processBlock` (`src/engine/AudioEngine.cpp:815`)

No locks, no heap allocation, no `Logger::pushRtEvent` needed in `AudioEngine`.

### 5. `src/model/ProjectState.cpp`
- **`TogglePlay` (around line 943-959):** Emit `Logger::instance().logInfo("transport", ...)` with action (`play`/`stop`), transport mode (`PAT`/`SONG`), `metronome`, and `countInBars`.
- **`TogglePause` (around line 983-999):** Emit `Logger::instance().logInfo("transport", ...)` with action (`resume`/`pause`), transport mode (`PAT`/`SONG`), `metronome`, and `countInBars`.
- **`ToggleMidiRecording` (around line 2298-2302):** Emit `Logger::instance().logInfo("midirec", midiRecording_ ? "MIDI Record: ON" : "MIDI Record: OFF")`.
- **`TriggerLiveNote` (around line 1021-1043):**
  ```cpp
  if (c.isNoteOn && midiRecording_ && isPlaying_)
  {
      const int barsRem = engine_.telemetry().countInBarsRemaining.load(std::memory_order_relaxed);
      const double remTicks = engine_.telemetry().countInRemainingTicks.load(std::memory_order_relaxed);
      const bool inPickupWindow = (barsRem > 0) && (remTicks <= kCountInPickupWindowTicks);
      if (barsRem == 0 || inPickupWindow)
      {
          const int64_t patLenTicks =
              static_cast<int64_t>(std::max(1, patternLength_)) * static_cast<int64_t>(kTicksPerSixteenth);
          int64_t startTick = currentPatternTickForRecording();
          const int64_t q = gridSnapQuantizeTicks(pianoRollSnap_);
          if (q > 0)
          {
              startTick = ((startTick + q / 2) / q) * q;
              if (startTick >= patLenTicks)
                  startTick = 0;
          }
          const int key = (c.channel << 8) | (c.midiNote & 0x7F);
          activeRecordedNotes_[key] = ActiveRecordedNote{
              startTick,
              std::clamp(c.velocity, 0.05f, 1.0f)};
          if (inPickupWindow)
          {
              Logger::instance().logInfo(
                  "midirec",
                  "Count-in pickup capture ch=" + std::to_string(c.channel)
                      + " note=" + std::to_string(c.midiNote)
                      + " remainingTicks=" + std::to_string(static_cast<int64_t>(std::llround(remTicks)))
                      + " startTick=" + std::to_string(startTick));
          }
      }
      else
      {
          Logger::instance().logInfo(
              "midirec",
              "Count-in drop (outside pickup window) ch=" + std::to_string(c.channel)
                  + " note=" + std::to_string(c.midiNote)
                  + " remainingTicks=" + std::to_string(static_cast<int64_t>(std::llround(remTicks))));
      }
  }
  else if (!c.isNoteOn && !activeRecordedNotes_.empty())
  {
      finalizeRecordedNote(c.channel, c.midiNote, currentPatternTickForRecording());
  }
  ```
- **`finalizeRecordedNote` and `finalizeAllRecordedNotes` (`src/model/ProjectState.cpp:4508-4575`):**
  Guard against staccato pickup release while still in count-in:
  ```cpp
  const bool stillInCountIn =
      engine_.telemetry().countInBarsRemaining.load(std::memory_order_relaxed) > 0;
  int64_t dur = 0;
  if (stillInCountIn && endTick <= rec.startTick)
      dur = minTicks;
  else if (endTick <= rec.startTick)
      dur = std::max<int64_t>(minTicks, patLenTicks - rec.startTick);
  else
      dur = std::max<int64_t>(minTicks, endTick - rec.startTick);
  dur = std::min<int64_t>(dur, std::max<int64_t>(1, patLenTicks - rec.startTick));
  ```

## Thread & Ownership Boundaries

| Component | Thread | Synchronization / Allocation |
|-----------|--------|------------------------------|
| `TransportClock::countInRemainingTicks()` | Audio RT thread | Pure arithmetic on owned fields, `noexcept`, zero alloc/locks |
| `EngineTelemetry::countInRemainingTicks` | Written by RT thread, read by message thread | `std::atomic<double>`, `memory_order_relaxed`, lock-free static-asserted |
| `ProjectState::applyCommand(TriggerLiveNote)` | Message / UI thread | Reads telemetry atomics; mutates `activeRecordedNotes_` and `pianoRoll` on message thread only |
| `Logger::instance().logInfo(...)` | Message / UI thread only | Layer 1 mutex-guarded file write; never called from RT audio thread |

## Layer 2 RT Logging Decision

No new `RtDiagKind` or `Logger::pushRtEvent` call is added because:
1. All count-in boundary capture/drop decisions happen in `ProjectState::applyCommand(TriggerLiveNote)` on the message thread where Layer 1 `logInfo` is already safe.
2. `Logger::drainRtEvents()` currently emits all Layer 2 events at `logWarn("rt", ...)`, which is intended for anomalies/overruns rather than normal count-in completions.

## Test Seams & Verification Strategy

- **Unit test seam (`tests/test_clock_and_sampler.cpp`)**: Drive `TransportClock` directly with no audio device or GUI. Verify `countInRemainingTicks()` across pre-roll start, mid-pre-roll, completion, pause/stop cancellation, `seekToTick()`, and `reset()`.
- **Headless integration seam (`tests/test_engine_and_state.cpp`)**: Instantiate `AudioEngine` + `SampleLoader(ManualSampleExecutor)` + `ProjectState` headless. Step `engine.processBlock(...)` deterministically to hit exact remaining-tick positions inside/outside the pickup window and across the boundary block, and also test `activePlan == nullptr` telemetry updates.
- **Logging verification (`tests/test_engine_and_state.cpp`)**: Initialize `Logger::instance().init(tempDir)` in a test section, run transport/record/pickup/drop commands, shut down logger, and assert expected `INFO` lines are present in the log file (mirroring existing logger tests if any).
- **CI execution**: Tests are written only; do not build or run locally unless explicitly requested. CI builds and executes the suite (including sanitizers/RT checks if configured).

## Reference Patterns

Per `.agents/references/golden-patterns.md`:
- **Section 3 (Real-Time Audio Engine, DSP & Lock-Free Messaging):**
  - `src/engine/AudioEngine.cpp:347`, `:414`, `:815` — existing telemetry publish sites for `countInBarsRemaining` (including `activePlan == nullptr`).
  - `src/engine/EngineTelemetry.h:20`, `:26`, `:39` — lock-free `std::atomic` fields and `reset()`.
  - `tests/test_clock_and_sampler.cpp:485-580` — `TransportClock` count-in unit test style.
- **Section 5 (Project State, Undo & Serialization):**
  - `src/model/ProjectState.cpp:1021-1043` and `:4496-4575` — live MIDI recording capture and finalization.
  - `src/model/ProjectState.cpp:1088`, `:1969`, `:2002` — Layer 1 `Logger::instance().logInfo(...)` usage on message thread.
  - `tests/test_engine_and_state.cpp:1252-1315` and `:1420-1440` — headless `ProjectState` live MIDI recording and count-in integration tests.

## Edge Cases & Early-Return Paths

- **`activePlan == nullptr` in `AudioEngine::processBlock` (`src/engine/AudioEngine.cpp:414`):** Must publish `telemetry_.countInRemainingTicks` alongside `countInBarsRemaining` so pickup window still works when no mixer plan is installed.
- **`SeekToTick` handler (`src/engine/AudioEngine.cpp:347`):** Must publish `countInRemainingTicks` (0.0 after seek cancels count-in).
- **Non-zero playback start position (e.g. tick `960`):** `TransportClock::currentTick()` returns `countInEndTick_` wrapped to pattern length during count-in, so `currentPatternTickForRecording()` returns `960` (not `0`), snapping the pickup note to the actual start tick.
- **Staccato note-off while still in count-in:** `stillInCountIn && endTick <= rec.startTick` assigns `minTicks` instead of `patLenTicks - rec.startTick` (avoids a full-bar stuck note).
- **Multi-note chord across boundary:** Each note in the chord shares the same `barsRem`/`remTicks` check and snaps independently to `startTick`.
- **`TogglePlay` before first `processBlock` callback:** `countInBarsRemaining` is still `0` until the audio thread drains `commandQueue_`, so existing test `tests/test_engine_and_state.cpp:1265` continues to pass unchanged.
- **Metronome off or `:countin 0`:** `countInBarsRemaining == 0` and `countInRemainingTicks == 0.0`, so recording behaves identically to before.
- **Empty `activeRecordedNotes_` on NoteOff:** Existing `!activeRecordedNotes_.empty()` guard unchanged.

## Approvals & Open Questions

1. **Pickup window size (`kCountInPickupWindowTicks`)**: Proposed default is `kTicksPerSixteenth` (`240.0` ticks = 1/16 note; `125 ms` at 120 BPM, `83 ms` at 180 BPM, `250 ms` at 60 BPM). Alternative: millisecond-based window converted via current BPM (e.g. `120 ms` capped to `<= kTicksPerSixteenth` or `<= kPpqn / 2`). **Confirm preferred window definition before Stage 2.**
2. **Base branch alignment**: This worktree branch (`t3/stage-1-49-count-in-downbeat-capture`) is currently based on `5a7f5c8` (which includes `AGENTS.md`, `preflight-audit`, and newer PRs #40-#44), whereas the ticket brief cited `main` at `6710a0c`. Confirm whether Stage 2 should branch/rebase against `5a7f5c8` (current HEAD) or `origin/main` (`9ff3f80`).
