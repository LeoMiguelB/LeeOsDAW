# Design

## Context

See proposal.md - Why. `AudioEngine::processBlock` drains live MIDI events at
the start of a callback and currently drops them when the event tick precedes
`countInEndTick()`. Scheduled pattern/song events use separate pre-roll gates.
`ProjectState` independently excludes MIDI recording while
`countInBarsRemaining` is nonzero.

The pending `transport-metronome-count-in` delta currently specifies suppressing
live-MIDI voices during pre-roll. This change supersedes that part of its
contract: audible monitoring is allowed throughout count-in, but recording and
scheduled playback remain gated until the downbeat.

## Goals / Non-Goals

**Goals:**
- Keep live note-on and note-off handling responsive through the final count-in
  beat without changing transport tick progression.
- Keep pre-roll input out of recorded takes and preserve first-note capture at
  the actual transport downbeat.
- Verify live audio and recorded MIDI behavior through deterministic,
  hardware-independent seams.

**Non-Goals:**
- Change count-in length, click placement, pattern/song scheduling, or audio
  input recording.
- Add event buffering, latency telemetry, or new real-time synchronization.

## Decisions

1. **Remove only the count-in rejection for live instrument events.** Keep
   event sample offsets and callback processing unchanged; this prevents
   pre-roll from swallowing live note-ons and their corresponding note-offs.
   Scheduled pattern/song event gates continue to use the transport start tick.
   Buffering notes until the downbeat was rejected because the user chose live,
   unrecorded monitoring during count-in.
2. **Keep the ProjectState recording gate.** Continue excluding note-ons while
   `countInBarsRemaining` is nonzero. After the clock reaches the downbeat,
   recording uses the existing playhead-to-pattern-tick conversion, so the
   first eligible note begins at the expected tick without a special recording
   offset or new state.
3. **Test at the engine and model seams.** A headless AudioEngine test checks
   that live input is rendered at its event offset during count-in while
   scheduled notes remain gated, and that disabled-count-in and later notes
   retain normal offsets. A ProjectState regression separately checks that
   count-in input is not recorded and the first post-count-in note is captured
   at the downbeat. These tests require no audio or MIDI device.
4. **Reconcile the earlier pending contract.** When implementing, update the
   live-MIDI clause in `transport-metronome-count-in`'s pending audio-engine
   delta (or otherwise ensure it is not archived as a conflicting rule).

## Risks / Trade-offs

- [Live notes are now audible during the pre-roll] → This is the user-confirmed
  behavior; scheduled playback and take capture remain gated.
- [A note started during count-in may be held across the downbeat] → Deliver
  both note-on and note-off normally; do not defer or synthesize either event.

## Migration Plan

No persisted data or public API changes. Apply the implementation and regression
tests together; rollback consists of restoring the pre-roll rejection for live
events and its corresponding spec clause.
