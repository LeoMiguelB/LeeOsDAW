# Design

## Context

Pattern mode and Song mode already compile authored notes through separate schedule paths: Pattern uses `CompiledNoteSchedule`, while Playlist Pattern clips use `CompiledPlaylistPlan.songNoteEvents`. Both paths convert scheduled events to `PluginEvent` and dispatch through the channel instrument before the Mixer DAG route.

The implementation should first add observations at scheduling, plugin dispatch, plugin-host, and mixer boundaries so the failing boundary is measurable. Existing `TestPluginNode` can serve as the deterministic instrument seam, but tests need direct event observation and a routing assertion rather than only aggregate audio peaks.

## Goals / Non-Goals

**Goals:**
- Prove authored note events are present and exact in Pattern and Song schedules.
- Prove exact `PluginEvent` delivery to channel instruments at sample offsets.
- Prove a deterministic instrument generates audio that survives the assigned mixer route.
- Prove CLAP host conversion/delivery independently of installed third-party plugins.

**Non-Goals:**
- Replacing Pattern/Song transport scheduling or unifying both paths wholesale.
- Changing live MIDI, hardware MIDI, recording, or plugin GUI behavior.
- Depending on Chopper or another installed plugin in automated tests.

## Decisions

- **Instrument test seam:** Extend or adapt a test plugin node to record NoteOn/NoteOff, pitch, velocity, and sample offsets in a lock-free test-visible structure. This keeps assertions hardware-independent and leaves real-time buffers allocation-free.
- **Boundary isolation:** Add focused tests for schedule compilation, engine plugin dispatch, plugin-host conversion, and mixer output. The suite should identify whether the defect is in pattern compilation, timeline flattening, dispatch conversion, or plugin routing.
- **Parity strategy:** For Song mode, account for `clip.startTick`, `clip.patternOffsetTicks`, trim duration, and loop origin. A common pattern-relative expectation can be compared to Pattern mode before adding timeline placement.
- **Fix minimal divergence:** Share scheduling helpers only if tests demonstrate a real divergence in data conversion or timing. Otherwise, correct the specific scheduling or dispatch boundary and keep transport-specific loops separate.
- **No real-time logging:** Use test-visible event state and existing assertions; do not add per-note logging inside the audio callback.

```mermaid
flowchart LR
    A[Authored Piano Roll Note] --> B[Compiled Pattern Schedule]
    A --> C[Compiled Playlist Plan]
    B --> D[Pattern Engine Dispatch]
    C --> E[Song Engine Dispatch]
    D --> F[Channel Plugin Event]
    E --> F
    F --> G[Deterministic Test Instrument]
    G --> H[Channel and Mixer Output]
```

## Risks / Trade-offs

- [Pattern loop or clip trim semantics can hide event timing] → Assert event tick and sample offset before and after timeline compilation, including loop boundaries.
- [Aggregate audio peaks can pass from steps or Audio clips] → Isolate the instrument test plugin and assert both observed plugin events and non-silent plugin/mixer output.
- [Test plugin state may add allocations or thread coupling] → Keep observation behind an independent test-only structure and perform event assertions outside the real-time callback.
- [Sandbox host tests may be too environment-dependent] → Provide fake CLAP or builtin test-plugin coverage that runs headlessly, with the third-party plugin test remaining optional.

## Migration Plan

No runtime migration or persisted format change is planned. Revert the targeted scheduling/dispatch fix and remove or retain regression tests independently if a change exposes an existing defect. Existing projects and plugin descriptors remain unchanged.
