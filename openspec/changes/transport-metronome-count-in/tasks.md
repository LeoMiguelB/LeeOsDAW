# Tasks

## 1. TransportClock pre-roll (unit seam)

- [x] 1.1 Add `countInBars_` / `countInEndTick_` / `countInActive_` state to
  `TransportClock` with `setCountInBars(int)` (clamp 0–8; 0 cancels a running
  pre-roll by jumping to `countInEndTick()`; a different positive value
  mid-pre-roll restarts pre-roll from the same start position),
  `countInBars()`, `countInEndTick()`, `isInCountIn()`,
  `countInBarsRemaining()`. Shift the tick origin back by
  `bars * kTicksPerBar` on stopped→playing transition in `setPlaying(true)`;
  cancel pre-roll in `setPlaying(false)` (jump to end tick), `reset()`, and
  `seekToTick()`. Normalise wrapped step indices for negative steps in
  `advanceBlock`. No heap, no locks (RT-safe).
- [x] 1.2 Unit tests (`tests/test_clock_and_sampler.cpp`, tag `[countin]`):
  2-bar pre-roll at 120 BPM/48 kHz emits beat step events at exact beat
  sample positions (0, 12000, …, 84000) and ends exactly at sample 96000 with
  step 0 firing at the start position; pause mid-pre-roll jumps to the start
  position with no resumed pre-roll; `setCountInBars(0)` mid-pre-roll starts
  pattern immediately; `seekToTick` and `reset` cancel; mid-pre-roll bars
  change restarts from the same start position; count-in from a non-zero
  seek start position ends at that position; count-in 0 is immediate.
  Verify with `RtAllocGuard`.

## 2. Engine plumbing and gating

- [x] 2.1 Add `AudioCommandType::SetCountInBars` (appended after
  `AllNotesOff`; `intValue` = effective bars) and handle it in
  `AudioEngine::processBlock`'s command switch via `clock_.setCountInBars`.
- [x] 2.2 Gate chunk rendering by `countInEndTick()`: Pattern scheduled
  events and Song note events skip `absTick < countInEndTick()`; Song
  automation skipped for chunks starting before the end tick; Song audio
  clips clamp their render window/read position to the end tick; live-MIDI
  triggers before the pre-roll end offset in a chunk are skipped. Behaviour
  unchanged when count-in is inactive (`countInEndTick()` = −inf).
- [x] 2.3 Trim recording input in `processBlockWithInput`: push only samples
  at/after the pre-roll end offset to `AudioRecorder`
  (≤1 in-flight block at play-press command latency is documented in
  design D5).
- [x] 2.4 Add `EngineTelemetry::countInBarsRemaining` (atomic int, reset to
  0) and store it on every `processBlock` exit path and the
  `SetPlayheadTick` command handler.
- [x] 2.5 Headless engine tests (`tests/test_piano_roll_and_fx_engine.cpp`,
  tag `[countin]`): note at tick 0 + 1-bar count-in → silent (voices gated)
  for exactly the pre-roll samples, first note energy at the pre-roll end
  sample offset; count-in 0 → immediate note; pause mid-pre-roll and
  `SetCountInBars(0)` mid-pre-roll → pattern starts immediately and next
  play has no phantom pre-roll. Recording test: manual-pump
  `AudioRecorder` `framesCaptured()` stays 0 across full pre-roll blocks
  (after the play command drains) and grows after pre-roll ends.
  Note in test comments: audible click energy during pre-roll is #11's
  assertion after #11 merges (blocked-by #11); the clock tests in 1.2 assert
  the beat step-event contract #11 consumes.

## 3. Command-layer forwarding

- [x] 3.1 `ProjectState`: push `SetCountInBars(effective)` from
  `ToggleMetronome`, `SetMetronomeEnabled`, and `SetMetronomeCountIn`
  handlers, and before `SetTransportPlaying(true)` in `TogglePlay` /
  `TogglePause` start paths. Effective = `metronomeEnabled_ ?
  metronomeCountInBars_ : 0`.
- [x] 3.2 Gate live-MIDI recording capture in the `TriggerLiveNote` handler
  while `telemetry.countInBarsRemaining > 0` (note-on capture and note-off
  finalisation deferred until after pre-roll).

## 4. Telemetry status indication

- [x] 4.1 If the statusline transport readout can consume
  `countInBarsRemaining` cheaply (single conditional read, no new plumbing),
  show a count-in indication while `> 0`; otherwise leave the telemetry seam
  for follow-up and say so in the PR. Never render negative pre-roll
  bar/beat values from the clock while counting in.

## 5. Documentation parity

- [x] 5.1 Update `docs/wiki/Ex-Commands-Reference.md` `:countin` section:
  pre-roll bars before playback/recording, click-per-beat via the metronome,
  metronome-off disables, cancellation behaviour, recording excludes
  pre-roll. Note the #11 dependency if the click is not yet merged.
- [x] 5.2 Check task-based docs (`docs/index.md`, `docs/keywords.md`,
  `docs/workflows/`) for a `:countin`/metronome mention and update in step;
  check `README.md` links. Use Mermaid, never ASCII art, for any diagram.

## 6. Verification (CI; do not build locally per repo rule)

- [ ] 6.1 CI runs the `default` preset test suite including the new
  `[countin]` clock and engine tests.
- [ ] 6.2 CI runs sanitizer presets (`asan-ubsan`, `tsan`; `radsan` if
  available) — RT path must stay allocation/lock-free.
- [ ] 6.3 PR states blocked-by #11, the every-beat-only simplification, and
  that audible-click-during-pre-roll verification completes when #11 merges.
