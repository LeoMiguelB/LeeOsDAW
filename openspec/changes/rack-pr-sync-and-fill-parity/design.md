# Design

## Context

See `proposal.md` — Why. Audit facts this design builds on: `ChannelModel` holds independent `stepMask` and `PianoRollClip` stores; Pattern-mode playback skips step hits on channels whose note schedule reports `channelUsesPianoRoll` (`src/engine/AudioEngine.cpp` step loop), and Song compilation mirrors the exclusion (`src/model/Playlist.cpp` `compilePlaylistPlan`). PianoRollPane renders only clip notes. Patterns live in a grow-only `std::vector<PatternData>` with no tombstone/clone/delete; playlist pattern clips reference patterns by index. Engine telemetry publishes only the pattern-wrapped `playheadTick`.

## Goals / Non-Goals

**Goals:**
- FL-parity rack↔PR visibility and playback without rewriting pattern storage (dual stores remain; step-notes are derived at the UI/router seam, not stored as notes).
- FL-exact fill preset surface (menu + palette) with Vim invocation surfaces retained.
- Small, well-seamed additions: `:clearpr`, `:pitch`, `:auto pan`, pattern clone/delete/rename, absolute song-tick telemetry.

**Non-Goals:**
- Full storage unification (single event store) — deferred; dual-store compromise accepted.
- Sidechain delivery to real plugins, sample-accurate plugin-param automation/recorded automation, playlist drag/move editing, swing/metronome/loop-region, per-step graph editor (velocity/pan/pitch lanes).
- Changing `:fill` grammar, stepMask/PianoRoll serialization shapes (except additive tombstone flag).

## Decisions

### 1. Step-notes derived at the UI seam, not stored
PianoRollPane and the router derive step-notes from the channel's `stepMask` (pitch 60, tick `step*240`, fixed minimum draw length, muted style) instead of materializing notes into the clip. Editing a step-note dispatches the existing step commands (`ToggleStep`/`SetStep`) so undo, pattern mirroring, and engine push reuse one path. Precedence: authored note at cursor wins (existing `TogglePianoRollNote` path); step toggle only when no authored note occupies the cursor pitch/tick. Visual operators keep operating on clip notes only — step-notes are excluded from yank/delete/transpose/quantize/resize ranges by construction (they are not in the clip).

```mermaid
flowchart LR
    subgraph Stores["Stored (unchanged)"]
        SM["stepMask"]
        Clip["PianoRollClip notes"]
    end
    subgraph Derived["Derived at UI seam"]
        SN["Step-notes pitch60<br/>min-length muted"]
        AN["Authored notes"]
    end
    SM --> SN
    Clip --> AN
    SN --> PR["PianoRollPane render"]
    AN --> PR
    PR -->|"Enter/click"| Prec{"Authored note<br/>at cursor?"}
    Prec -->|"yes"| NoteCmd["TogglePianoRollNote"]
    Prec -->|"no, on step-note"| StepCmd["ToggleStep / SetStep"]
    NoteCmd --> Clip
    StepCmd --> SM
```

### 2. Remove the PR-shadows-steps exclusion at both evaluation sites
Pattern-mode step loop no longer skips channels with `channelUsesPianoRoll`; Song compilation emits step events regardless of clip content (pitch 60, vel 1.0, NoteOn-only, as today). The schedule's `channelUsesPianoRoll` flag becomes informational only. This also neutralizes the out-of-range-notes muting trap: steps can no longer be silenced by clip content; out-of-range authored notes remain stored and resume sounding if the pattern lengthens (accepted, documented).

```mermaid
flowchart LR
    Steps["Step crossings<br/>(all channels)"] --> Fire["Trigger voice / plugin NoteOn 60"]
    Notes["Note schedule events"] --> Fire2["NoteOn/Off/Slide"]
    Fire --> Mix["Channel output"]
    Fire2 --> Mix
```

### 3. Fill preset surface narrowed at the UI layer only
Right-click menu items become exactly IDs for every=2/4/8 replace; palette entries become fill2/fill4/fill8/fill_clear. `simulateFillSteps` and the `FillChannelSteps` command are unchanged (generic intervals/modes remain reachable via `:fill` and `<count>F`). No command-format break.

### 4. New Ex-commands as thin command structs over existing seams
- `ClearPianoRollChannel{channel,useFocusedChannel}` → `clip.clear()` + `rebuildAndPushNoteSchedule()` (undoable via snapshot).
- `SetChannelPitch{channel,useFocusedChannel,semitones}` → `pitchSemitones` + existing `pushChannelParams` (trigger-time snapshot already implemented in the voice pool; slides re-read live).
- `:auto pan` is a parser branch producing `AddAutomationClip` with `targetKind=MixerPan`; engine evaluation for pan already exists.
- Pattern ops: `ClonePattern{sourceIndex,useActive,name}`, `DeletePattern{patternIndex}`, `RenamePattern{patternIndex,useActive,name}`. `PatternData` gains `bool tombstone=false`, serialized as an optional field (absent = false) for backward compatibility. Clone syncs the active pattern out first, copies the source slot, finds the first tombstone-or-append slot, then selects it. Delete refuses when one live pattern remains, tombstones the slot, erases playlist clips referencing it, and falls back to the first live pattern when the active slot is deleted. Selecting a tombstone revives it as a fresh pattern (current `patternLength_`). Song compilation defensively skips clips whose pattern slot is tombstoned.

```mermaid
flowchart LR
    Cmd["Ex / Vim / mouse"] --> Router["ModalInputRouter<br/>(+ GridContext.readStep)"]
    Router --> PC["ProjectCommand"]
    PC --> PS["ProjectState handler<br/>+ undo snapshot"]
    PS --> Stores2["stepMask / clips / patterns_[tombstone]"]
    PS --> Engine["Engine queues:<br/>SetChannelSteps / note schedule / playlist plan"]
```

### 5. Absolute song tick telemetry
Add `songTick` atomic to `EngineTelemetry`, published from the clock's absolute total each block (reset with the clock on stop-rewind). PlaylistPane derives playhead as `songTick % songLength` (songLength = 0 guarded). Pattern-wrapped `playheadTick` is unchanged for pattern-relative displays.

## Risks / Trade-offs

- **[Risk] Double-triggering when the same hit exists as step + note** → Accepted per shared-understanding decision (mirrors FL unified events sounding once per authored event; here two stores = two events). Documented in wiki.
- **[Risk] Tombstone slots complicate pattern bank invariants** (selection, serializer counts, `patterns_.size()` growth) → Mitigation: single helper `firstLivePattern()`/`livePatternCount()`; defensive skip in Song compile; serializer round-trip tests including tombstone + legacy file without the flag.
- **[Risk] Step-note hit-testing colliding with authored-note gestures in PianoRollPane mouse + router Enter paths** → Mitigation: one shared precedence rule implemented in both seams, covered by router unit tests and UI smoke parity tests.
- **[Risk] Scope size (5 areas)** → Mitigation: grouped tasks with per-group tests; deferred items explicitly listed as non-goals so nothing is silently half-done.

## Open Questions

- None blocking: all user-facing branches were settled in the grilling rounds (2026-12-29).
