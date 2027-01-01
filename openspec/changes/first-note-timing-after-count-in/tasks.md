# Tasks

## 1. Live monitoring through count-in

- [x] 1.1 Remove the pre-roll rejection for live instrument events in
  `src/engine/AudioEngine.cpp` and add a deterministic headless regression in
  `tests/test_piano_roll_and_fx_engine.cpp`; verify a live event is rendered at
  its provided sample offset during count-in, scheduled pattern events remain
  gated until the downbeat, and count-in-disabled/subsequent events keep normal
  timing.

## 2. MIDI recording boundary and contract

- [x] 2.1 Add a `ProjectState` regression in `tests/test_engine_and_state.cpp`;
  verify a note played during count-in is not captured, the first note played
  at the downbeat is recorded at the expected tick, and a later note is
  unchanged.
- [x] 2.2 Reconcile the live-MIDI clause in
  `openspec/changes/transport-metronome-count-in/specs/audio-engine/spec.md`
  with this change so it no longer requires muting live input; verify the
  updated OpenSpec changes pass `openspec validate`.

## 3. User documentation

- [x] 3.1 Document audible live monitoring and count-in recording boundaries
  in `docs/wiki/Ex-Commands-Reference.md`,
  `docs/workflows/navigate-and-customize.md`, and
  `docs/workflows/record-and-export.md`; keep `docs/index.md`,
  `docs/keywords.md`, and `README.md` links accurate. Verify the docs describe
  live sound and recorded MIDI separately and `git diff --check` passes.

## Workflow follow-up

- Update issue #29 with the change name and branch when implementation starts;
  after opening the PR, add its URL and set the issue status to under-review.
- Check for a project-board item when updating issue status; the issue
  currently has no linked project item.
- Do not build or run tests locally. Verify the focused headless regressions
  through CI before marking the issue complete.
