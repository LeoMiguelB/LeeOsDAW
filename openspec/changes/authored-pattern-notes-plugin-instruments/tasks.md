# Tasks

## 1. Add deterministic observation seams

- [x] 1.1 Add test-only or headless instrument event observation for channel, pitch, velocity, sample offset, and NoteOn/NoteOff, and verify existing test-plugin unit coverage preserves it.
- [x] 1.2 Add a Pattern-mode engine regression that authors a later Piano Roll note and a deterministic synth, and verify exact plugin events and non-silent mixer-routed output rather than step/audio peaks.
- [x] 1.3 Add a Song-mode Playlist Pattern regression that authors the same note, and verify plugin event parity adjusted for clip start, pattern offset, trim, and loop placement.

## 2. Diagnose and correct authored-note scheduling

- [x] 2.1 Add or strengthen schedule-compiler assertions for Pattern and Playlist note/tick data, and verify compiled NoteOn/NoteOff pitch, velocity, channel, and duration remain exact.
- [x] 2.2 Correct the Pattern-mode boundary if tests show missing or mis-timed plugin dispatch, and verify the Pattern regression observes exact sample offset and NoteOff timing.
- [x] 2.3 Correct the Song-mode Pattern clip boundary if tests show timeline flattening or loop divergence, and verify its event parity with Pattern mode.

## 3. Strengthen plugin-host and mixer verification

- [x] 3.1 Add or complete a fake-CLAP or deterministic host-boundary test for NoteOn/NoteOff conversion and plugin delivery, and verify it requires no installed third-party plugin.
- [x] 3.2 Verify the deterministic test synth remains audible after channel and Mixer DAG routing in both Pattern and Song mode.
- [x] 3.3 Verify no per-note real-time logging or RT allocation is introduced by reviewing callback/test code and CI RT-allocation assertions.

## 4. Regression and manual evidence

- [x] 4.1 Run the repository's CI test suites covering Channel Rack steps, Pattern playback, Song playback, plugin sandboxing, and count-in, and verify existing intent remains unchanged.
- [ ] 4.2 Perform a manual Chopper reproduction with an authored Pattern note and record that sound is produced in Pattern playback.

## Workflow follow-up

- Archive this change after implementation and review requirements are satisfied.
- Reference this change from issue 23 as implementation tracking evidence.
