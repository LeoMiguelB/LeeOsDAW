# Design: `:countin` pre-roll bars before transport starts

## Context

`:countin <0-8>` stores `metronomeCountInBars_` in `ProjectState`
(`src/model/ProjectState.cpp:2415`) with no consumer. `TransportClock` has no
pre-roll concept. Click rendering is prerequisite #11 (open, parallel
worktree, no commits yet); this change must not duplicate #11's plumbing
(`SetMetronomeEnabled`, engine metronome flag, beat-click rendering).

## Decisions

### D1. Pre-roll lives in `TransportClock` as a negative-origin offset

On a stopped/paused → playing transition with `countInBars_ > 0`, the clock
shifts its tick origin back by `countInBars_ * kTicksPerBar` from the current
position (the transport start position: 0 after stop-rewind, the seek target
after a stopped seek, or the preserved playhead on pause-resume).

- `countInEndTick_` = start position. `isInCountIn()` ⇔
  `countInActive_ && totalTicks_ < countInEndTick_`.
- `segmentStartTicks_`, `lastBlockStart/EndTotalTicks_` shift by the same
  delta; `lastFiredStepTotalIndex_` shifts by `-countInBars * 16` steps;
  sample counters (`totalSamples_`, `segmentStartSample_`) are untouched, so
  `advanceBlock` math and beat sample offsets are unchanged.
- Step-crossing events keep firing during pre-roll, at exact beat offsets.
  Beat detection for #11 (`stepIndex % 4 == 0`, accent at `% 16 == 0`) works
  unchanged: wrapped step indices are normalised with
  `((idx % steps) + steps) % steps` so negative pre-roll steps wrap
  correctly. One click per beat, downbeat accented by #11's rule — the
  user-approved simplification (no subdivision, no special accent pattern).
- `countInBarsRemaining()` = `ceil((countInEndTick_ - totalTicks_) /
  kTicksPerBar)` while counting in, else 0. `countInEndTick()` defaults to
  `-1e18` (no pre-roll) so engine gating comparisons are inert when count-in
  is unused.

Why negative origin instead of a separate pre-roll sample counter in the
engine: any pattern/song length stays in sync. Pattern/song evaluation loops
over absolute ticks; with the origin shifted, events at/after
`countInEndTick()` fall out of the existing loop math at their correct
sample offsets with no chunk splitting and no assumption that the pattern
length divides a bar (e.g. a 5-step pattern). A sample-counter design would
need per-chunk splitting at the pre-roll boundary in every render path.

### D2. Engine gates by tick, not by chunk

In `AudioEngine::processBlock`'s chunk loop, scheduling uses absolute ticks:

- **Pattern mode**: skip scheduled events with `absTick < countInEndTick()`.
- **Song mode**: skip note events with `absTick < countInEndTick()`; skip
  automation evaluation for chunks starting before `countInEndTick()`
  (at most one chunk of automation is applied one chunk late on the
  straddle chunk); clamp audio-clip windows to `>= countInEndTick()` —
  render offset and source read position are computed from
  `max(startTotal, countInEndTick())` so a clip straddling the boundary
  starts at its correct source offset at the boundary sample.
- **Live MIDI**: skip triggers whose sample offset precedes the pre-roll end
  offset `ceil((countInEndTick() - startTotal) / tps)` within the chunk
  (0 when not counting in).
- **Voices already sounding** are not killed: pre-roll only suppresses new
  triggers. On play-from-stop the pool is empty (stop/seek already call
  `allNotesOff()`), so nothing rings into the pattern start.

The `plan == nullptr` early-return path needs no gating (no voices); #11
adds clicks there from the same step events.

### D3. Cancellation semantics (all clean, no phantom starts)

| Trigger | Behaviour |
|---|---|
| Stop (`SetTransportPlaying{false, reset=true}`) | `setPlaying(false)` cancels pre-roll; `reset()` clears count-in state. Next play re-evaluates from the then-current effective bars. |
| Pause (`SetTransportPlaying{false, reset=false}`) | Cancels pre-roll by jumping the clock to `countInEndTick()` (the start position). Resume plays the pattern immediately from there — no resumed pre-roll, no stuck negative tick. |
| Seek (`SetPlayheadTick`) | `seekToTick()` clears count-in, then seeks. If the seek command also starts playback from stopped, a fresh pre-roll runs from the seek target. |
| `:metronome off` mid-count-in | `ProjectState` pushes effective count-in 0 → `SetCountInBars(0)` cancels pre-roll by jumping to `countInEndTick()`; pattern starts immediately, transport keeps playing. |
| `:countin N` change mid-count-in | Restart pre-roll: jump to `countInEndTick()`, then shift origin back by the new `N` bars from the same start position. `N = 0` is the cancel row above. |
| Transport-mode switch / `reset()` | Clears count-in (`reset()`), or preserves position without pre-roll (mode switch preserves playhead; a counting-in clock keeps its shifted origin — ticks are mode-independent). |

`setPlaying(true)` while already playing (including during pre-roll) is a
no-op for count-in: no re-trigger, no double shift.

### D4. Effective count-in is computed in `ProjectState`, not the engine

The engine/clock only store a single integer, `countInBars_` — the
*effective* bars (0 when the metronome is off). `ProjectState` pushes
`SetCountInBars(metronomeEnabled_ ? metronomeCountInBars_ : 0)`:

- from `ToggleMetronome` / `SetMetronomeEnabled` handlers,
- from `SetMetronomeCountIn` handler,
- before `SetTransportPlaying(true)` in `TogglePlay` / `TogglePause` start
  paths (belt-and-braces against stale engine state).

This keeps #11's `SetMetronomeEnabled` as the single metronome-flag channel
when it lands, and count-in needs no engine metronome flag of its own.
`SetCountInBars` is appended at the end of `AudioCommandType` to minimise
overlap with #11's enum addition.

### D5. Recording excludes pre-roll

- **Audio**: `processBlockWithInput` trims input before the pre-roll end
  offset (computed from `clock_.totalTicks()` / `ticksPerSample()` at push
  time) and pushes only the remainder to `AudioRecorder`. Known boundary:
  the input block in flight when the play command is drained inside
  `processBlock` (input is pushed before command drain) may capture at most
  one block — the same command-latency any transport command has. All
  subsequent pre-roll blocks capture nothing.
- **Live MIDI**: `ProjectState`'s `TriggerLiveNote` recording capture is
  skipped while `telemetry.countInBarsRemaining > 0`; note-off finalisation
  is likewise deferred until after pre-roll (a note held across the boundary
  finalises at its release tick). Pre-roll playing never lands in a take at
  a wrapped/negative tick.
- Record-arm state is untouched: arming during count-in isallowed; capture
  simply starts when the pattern starts.

### D6. Telemetry / status indication

`EngineTelemetry::countInBarsRemaining` (atomic int) is stored alongside the
existing playhead telemetry on every `processBlock` exit path (and the
`SetPlayheadTick` handler). It is the seam a statusline "COUNT-IN n" readout
consumes; UI wiring is included only if it is a one-line statusline read,
otherwise the telemetry field alone satisfies "indication if cheap".

## Test seams

- **Unit** (`TransportClock`, pure/deterministic, no device):
  pre-roll activation on play-from-stop with bar-exact beat step events at
  exact sample positions (`120 BPM @ 48 kHz`: beat = 12000 samples, bar =
  48000); pre-roll end lands exactly on the start tick with step 0 firing
  there; pause/`countin 0`/seek/reset cancel semantics; resume-from-pause
  has no pre-roll; mid-pre-roll bars change restarts cleanly; count-in from
  a non-zero seek start position.
- **Headless engine** (`AudioEngine`, deterministic block stepping, no
  device): pattern with a note at tick 0 + 1-bar count-in → output is
  silent (voices gated; clicks land only when #11 merges — see below) for
  exactly the pre-roll samples, first note energy at the pre-roll end
  sample; count-in 0 → immediate first note; cancel via pause and via
  `SetCountInBars(0)` mid-pre-roll → no phantom delayed start on next play.
- **Recording**: `AudioRecorder` manual-pump seam — `framesCaptured()` stays
  0 across full pre-roll blocks after the play command drains, then grows
  after pre-roll ends.
- **#11 contract test**: the clock unit test asserts beat step-crossing
  events fire at exact beat sample positions *during* pre-roll — that is
  precisely the sequence #11 renders clicks from. An audible-click-energy
  assertion during pre-roll can only be written after #11 merges; this PR is
  blocked-by #11 and must not claim it.
- **Sanitizers**: RT path touches no heap/locks (`RtAllocGuard` in tests);
  run `asan-ubsan` and `tsan` (and `radsan` if time permits) presets.

## Flow

```mermaid
sequenceDiagram
    participant PS as ProjectState
    participant ENG as AudioEngine
    participant CLK as TransportClock
    participant REC as AudioRecorder
    PS->>ENG: SetCountInBars(effective)
    PS->>ENG: SetTransportPlaying(true)
    ENG->>CLK: setPlaying(true) → shift origin back N bars
    loop Pre-roll (clock advancing, beat step events firing)
        ENG->>CLK: advanceBlock()
        ENG-->>ENG: gate voices/automation/clips/live MIDI before countInEndTick
        ENG-->>REC: trim input before countInEndTick
    end
    CLK-->>ENG: totalTicks reaches countInEndTick
    ENG-->>ENG: normal playback from start position, in sync
```

## Risks

- Merge overlap with #11 in `AudioTypes.h` (enum) and `AudioEngine.cpp`
  (command switch + both `processBlock` paths). Expected and trivial;
  flagged blocked-by #11 in the PR.
- `currentTick()` returns negative values during pre-roll; consumers that
  wrap (`currentPatternTickForRecording`) already handle negatives, and
  telemetry exposes `countInBarsRemaining` so UI code need not interpret
  negative ticks. `currentBar()` during pre-roll can read ≤ 0 — statusline
  must prefer the count-in readout while `countInBarsRemaining > 0`.
