# Proposal

## Why

The count-in's final click occurs one beat before the transport downbeat. Live
note-ons during that gap are currently discarded by the engine, while MIDI
recording separately ignores notes until the downbeat; the first attempted
note can therefore seem delayed or missing even though later notes work. The
user confirmed that live notes should remain audible during count-in but must
not be written to the take until playback starts.

## What Changes

- Keep count-in transport and pattern/song timing unchanged, but stop suppressing
  live note monitoring during the pre-roll.
- Continue excluding live MIDI from recorded takes until the actual transport
  downbeat; notes recorded from that point use the expected musical tick.
- Add deterministic headless regressions that characterize live sound and MIDI
  recording separately, including count-in-disabled and subsequent-note cases.
- Update count-in documentation to describe live monitoring and recording
  behavior.

## Capabilities

### New Capabilities

None.

### Modified Capabilities

- `audio-engine`: live MIDI monitoring remains responsive during count-in while
  scheduled pattern/song events retain their existing pre-roll gate.
- `live-recording-and-export`: live MIDI capture begins at the transport
  downbeat and excludes count-in notes.

## Impact

The change affects live MIDI event handling in `src/engine/AudioEngine.cpp`,
the existing live MIDI recording seam in `src/model/ProjectState.cpp`, and
focused headless tests in `tests/test_piano_roll_and_fx_engine.cpp` and
`tests/test_engine_and_state.cpp`. Count-in documentation in `docs/wiki/` and
the task-based docs will be updated for the user-visible monitoring behavior.
