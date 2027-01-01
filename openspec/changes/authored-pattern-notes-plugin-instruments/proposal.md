# Proposal

## Why

Authored Piano Roll notes in Pattern mode and Pattern clips in Song mode can fail to reach a channel instrument plugin, while existing tests may pass on step hits or unrelated audio clips. Issue 23 requires a deterministic boundary-by-boundary fix proving that scheduling, plugin event delivery, and mixer routing all preserve authored note data.

## What Changes

- Add deterministic engine and plugin-host regression coverage for authored Pattern Piano Roll notes.
- Verify exact NoteOn/NoteOff channel, pitch, velocity, sample offset, and duration timing in Pattern and Song modes.
- Verify Pattern-relative events remain equivalent when compiled into Playlist timeline events.
- Verify the test instrument emits deterministic audio that survives channel and mixer routing.
- Add a fake-CLAP or host-boundary test that proves note-event conversion and delivery without installed third-party plugins.
- Fix the first demonstrated scheduling, dispatch, conversion, or routing defect only; do not replace transport or plugin architecture.

## Capabilities

### New Capabilities

- None.

### Modified Capabilities

- `piano-roll`: Clarify that authored melodic notes are delivered to channel instrument plugins in Pattern mode with exact sample-accurate NoteOn/NoteOff and instrument-audible output.
- `playlist-arrangement`: Clarify Pattern clip playback parity, including placement, pattern offsets, loop boundaries, and plugin event delivery in Song mode.
- `plugin-hosting`: Clarify the deterministic note-event conversion and delivery contract for hosted channel instruments, including fake-plugin/headless coverage.
- `audio-engine`: Clarify deterministic headless verification of authored-note scheduling through plugin dispatch and mixer routing.

## Impact

- Pattern note compilation and Pattern/Song scheduling in `src/model/PianoRoll.cpp`, `src/model/Playlist.cpp`, and `src/engine/AudioEngine.cpp`.
- Channel plugin event conversion and dispatch in `src/engine/`.
- Headless test doubles and deterministic engine/plugin-host tests under `tests/`.
- No public UI, keybinding, transport, or plugin format behavior changes are expected.
