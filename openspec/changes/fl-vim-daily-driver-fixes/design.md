# Design: FL Studio + Vim Daily-Driver Fixes (Pass 1)

## Context

See `proposal.md` for motivation and scope. All changes operate within LeeOsDAW's existing three-layer architecture:
- **Real-Time Audio Engine (`src/engine/`)**: Lock-free SPSC `AudioCommand` queue (`AudioEngine::commandQueue()`), `TransportClock` (960 PPQN), `SamplerVoicePool`, `CompiledAudioPlan`, `CompiledNoteSchedule`, `CompiledPlaylistPlan`. Zero heap allocations, zero locks, and zero disk I/O are permitted on the audio thread (`LEEOS_NONBLOCKING`).
- **Headless Model & Input Layer (`src/model/`)**: Pure C++20 `ModalInputRouter`, `ProjectState`, `UndoStack`, `PlaylistModel`, `PlaylistGridGeometry`, `PianoRollClip`, `CommandParser`, `FuzzyPaletteModel`. Every mutation flows through `ProjectState::applyCommand(const ProjectCommand&)`.
- **JUCE UI Layer (`src/ui/`)**: Thin views (`WorkspaceComponent`, `PlaylistPane`, `PianoRollPane`, `MixerPane`, `ChannelRackPane`, `TransportBar`, `StatuslineBar`, `FuzzyPaletteOverlay`) that pull state in `updateViewState(...)`, dispatch `ProjectCommand`s, and expose deterministic headless `simulate*` helpers so offscreen UI smoke tests run with zero real X11 windows.

## Goals / Non-Goals

**Goals:**
- Isolate all new viewport math, hit-testing, held-key deduplication, and undo-transaction coalescing in pure C++20 seams testable without JUCE windows or audio hardware.
- Keep mouse interactions and Vim keybindings 100% equivalent through the same `ProjectCommand` pipeline.
- Preserve strict RT-safety (`build-rtsan`, `build-tsan`, `build-asan`, `build`) for playhead seeking (`SetPlayheadTick`), live note audition (`TriggerLiveNote`), and FX slot reordering (`ReorderMixerFx`).
- Keep both `docs/wiki/` and task-based `docs/` (`docs/index.md`, `docs/keywords.md`, `docs/workflows/`) plus `README.md` synchronized.

**Non-Goals:**
- Pass 2+ features (e.g., Piano Roll velocity lane graphics, Mixer horizontal scroll beyond 17 strips, Playlist clip fade handles, audio clip waveform zooming inside clips, or multi-clip selection drag).
- Breaking changes to `.leeos` project serialization schema (`schemaVersion = 2` remains backward-compatible; viewport scroll/zoom state is ephemeral UI state).

## Architecture Overview

```mermaid
flowchart LR
    subgraph UI["JUCE UI Panes (Thin Views)"]
        PL["PlaylistPane + Ruler<br/>(PlaylistViewport)"]
        PR["PianoRollPane + Ruler<br/>(PianoRollViewport)"]
        MX["MixerPane + 8-Slot FX<br/>(MixerFxInspectorLayout)"]
        CR["ChannelRackPane<br/>(ChannelRackViewport)"]
        TB["TransportBar"]
        WS["WorkspaceComponent<br/>(HeldKeyTracker + Audition Timer)"]
    end

    subgraph Model["Pure C++20 Model & Router"]
        MR["ModalInputRouter<br/>(showcmd, arrows, gg/G, g&lt;Space&gt;,<br/>Mixer FX, PR Visual, Ctrl-w stack)"]
        PS["ProjectState<br/>(Undo Transaction Seam,<br/>Overlap Delete, ReorderMixerFx)"]
        US["UndoStack (128)"]
    end

    subgraph RT["RT Audio Engine (Lock-Free)"]
        Q["SpscQueue&lt;AudioCommand&gt;"]
        TC["TransportClock::seekToTick"]
        AE["AudioEngine::processBlock"]
    end

    WS --> MR
    PL --> PS
    PR --> PS
    MX --> PS
    CR --> PS
    TB --> PS
    MR --> PS
    PS <--> US
    PS -->|"SetPlayheadTick / TriggerLiveNote / SwapPlan"| Q
    Q --> AE
    AE --> TC
```

## Decisions

### 1. Pure C++20 Viewport & Geometry Seams (Playlist, Piano Roll, Channel Rack, Mixer FX)
- **Decision**: Introduce small, header-only or model-layer pure C++20 structs for viewport state and hit-testing:
  - **`PlaylistViewport`** (in `src/model/Playlist.h/.cpp`): Holds `firstVisibleTrack` (`0..kMaxPlaylistTracks - visibleTracks`), `visibleTracks` (default `8`), `firstVisibleBar` (`0..256 - visibleBars`), and `visibleBars` (discrete zoom table `{4, 8, 16, 32}`, default `8`). Provides `followCursor(int track, int64_t tick)`, `scrollTracks(int delta)`, `scrollBars(int delta)`, `zoomBars(int dir)`, and updates `PlaylistGridGeometry` with `firstVisibleTrack` and `firstVisibleBar` so `pointToSlot(...)` and `pointToRulerTick(...)` automatically work across all 16 tracks and 256 bars for clicks, OS/Browser DnD drops, and clip drag-to-move.
  - **`PianoRollViewport`** (in `src/model/PianoRoll.h/.cpp`): Holds `baseMidiNote` (`0..127 - visibleNotes`), `visibleNotes` (default `25`), `firstVisibleTick`, and `visibleTicks` (clamped between `4 * kTicksPerSixteenth` and `patternTotalTicks`). Provides `followCursor(int midiNote, int64_t tick, int64_t patternTotalTicks)`, `scrollPitch(int deltaSemitones)`, `scrollTicks(int64_t deltaTicks, int64_t patternTotalTicks)`, `zoomTicks(int dir, int64_t patternTotalTicks)`, and `PianoRollGridGeometry` with `pointToCell(...)`, `hitTestNoteEdge(...)` (`6 px` right-edge resize zone vs. body move), and `pointToRulerTick(...)`.
  - **`ChannelRackViewport`** (in `src/ui/ChannelRackPane.h/.cpp` or a pure helper struct): Tracks `scrollRow_` (`0..max(0, channelCount - visibleRows)`), computes `visibleRows = max(1, (height - kHeaderHeight - 6) / (kRowHeight + kRowPadding))`, auto-follows `cursor_.channel`, handles `mouseWheelMove`, and offsets `rowBounds(ch)` and `targetRowForY(y)` by `scrollRow_`.
  - **`MixerFxInspectorLayout`**: Pure geometry helper inside `MixerPane` reserving a right-side column (e.g., `176 px` when width allows) for the focused strip's 8 FX slots (`kMaxFxSlotsPerInsert = 8`), computing slot row rects and per-slot bypass LED rects so painting, mouse clicks, right-click menus, and headless `simulateFxSlotClick`/`simulateFxBypassClick` share identical geometry.
- **Alternatives Considered**: Using JUCE `juce::Viewport` wrapper components. Rejected because `juce::Viewport` couples scrolling to JUCE's widget tree, complicates synchronized headers/rulers/key strips, and makes pure C++20 unit testing harder.

### 2. `PLAY` Mode Key-Up Wiring & Repeat Deduplication (`HeldKeyTracker`)
- **Decision**: Create a pure C++20 `HeldKeyTracker` (in `src/model/ModalInputRouter.h` or `src/ui/WorkspaceComponent.h`) storing active `(keyCode -> char)` pairs for QWERTY MIDI keys.
  - On `WorkspaceComponent::keyPressed(const juce::KeyPress&)` in `InputMode::PlayQwerty`: if `HeldKeyTracker::onKeyDown(keyCode, ch)` returns `false` (already held via OS key auto-repeat), drop the duplicate event so synth/808 voices are not retriggered repeatedly.
  - Override `WorkspaceComponent::keyStateChanged(bool isKeyDown)`: query `juce::KeyPress::isKeyCurrentlyDown(keyCode)` via an injectable predicate `std::function<bool(int)>` (defaulting to `juce::KeyPress::isKeyCurrentlyDown`) inside `HeldKeyTracker::pollReleased(isDownFn)` and emit `KeyInput{ch, ..., isKeyUp = true}` for every released key.
  - On leaving `InputMode::PlayQwerty` (e.g., `Esc`), `HeldKeyTracker::clear()` resets state cleanly alongside `cmd::AllNotesOff`.
- **Alternatives Considered**: Polling key states on the 30 Hz `timerCallback()`. Rejected as primary mechanism because 33 ms latency feels sluggish for live playing; `keyStateChanged(bool)` fires immediately on OS key-up events.

### 3. Lock-Free Playhead Seeking (`SetPlayheadTick` & `g<Space>`)
- **Decision**:
  - Add `cmd::SetPlayheadTick{ int64_t tick; bool startPlaying = false; }` in `ProjectCommand.h` (non-undoable in `isUndoableCommand`).
  - Add `AudioCommandType::SetPlayheadTick` in `AudioTypes.h` (`doubleValue = static_cast<double>(tick)`, `boolValue1 = startPlaying`).
  - Add `TransportClock::seekToTick(int64_t tick) noexcept`: clamps `tick >= 0`, sets `totalTicks_`, `lastBlockStartTotalTicks_`, `lastBlockEndTotalTicks_`, `segmentStartTicks_`, resets `segmentStartSample_ = totalSamples_`, and sets `lastFiredStepTotalIndex_ = static_cast<int64_t>(std::floor(totalTicks_ / kTicksPerSixteenth)) - 1` (so a seek landing exactly on a step boundary fires that step cleanly on the next block without re-firing earlier steps).
  - In `AudioEngine::processBlock`: handle `AudioCommandType::SetPlayheadTick` before advancing the clock: call `voicePool_.allNotesOff()`, reset `activePlaylistPlan_` audio clip `wasPlaying` flags so audio clips seek/re-enter cleanly, call `clock_.seekToTick(tick)`, optionally set `clock_.setPlaying(true)` if `boolValue1` is true, and immediately refresh `telemetry_` (`playheadTick`, `songTick`, `currentStep`, `currentBar`, `currentBeat`, `isPlaying`).
  - Add clickable ruler strips (`kRulerHeight = 20`) below headers in `PlaylistPane` and `PianoRollPane` dispatching `cmd::SetPlayheadTick{snappedTick, false}`.
  - Wire `g<Space>` in `ModalInputRouter::handleNormal`: in `Playlist`, dispatches `cmd::SetPlayheadTick{cursor_.playlistTick, true}`; in `PianoRoll`, dispatches `cmd::SetPlayheadTick{cursor_.noteTick, true}`; in `ChannelRack`, dispatches `cmd::SetPlayheadTick{cursor_.step * kTicksPerSixteenth, true}`.
- **Alternatives Considered**: Reusing `TogglePause` + stepping. Rejected because `TransportClock` had no direct seek primitive and seeking must be atomic and sample-accurate.

### 4. Mixer 8-Slot FX Inspector, `cmd::ReorderMixerFx`, and Keyboard Navigation
- **Decision**:
  - Add `cmd::ReorderMixerFx{ CommandTarget target; int fromSlot; int toSlot; }` (undoable) and `ProjectState::reorderMixerFxPlugin(int nodeId, int fromSlot, int toSlot)` which bounds-checks both slots against `mixerFxSlots_[nodeId].size()`, swaps them, calls `syncMixerNodeFxSpecs(nodeId)`, and calls `rebuildAndPushPlan()`.
  - In `ModalInputRouter::handleNormal` when `focusedPane_ == FocusedPane::Mixer`:
    - `1`–`8` (when `pendingCount_ == 0` and `!key.ctrl`): sets `cursor_.fxSlot = (key.ch - '1')`.
    - `Ctrl-j` / `Ctrl-k`: increments / decrements `cursor_.fxSlot` clamped to `[0, kMaxFxSlotsPerInsert - 1]`.
    - `b`: dispatches `cmd::ToggleFxBypass{currentTarget(), cursor_.fxSlot}`.
    - `x`: dispatches `cmd::RemoveFxPlugin{currentTarget(), cursor_.fxSlot}`.
    - `J` / `K` (`Shift+j` / `Shift+k`): dispatches `cmd::ReorderMixerFx{currentTarget(), cursor_.fxSlot, cursor_.fxSlot ± 1}` and moves `cursor_.fxSlot` along with the moved plugin.
    - `go` / `gr`: already pass `cursor_.fxSlot` via `OpenPluginEditor{currentTarget(), cursor_.fxSlot}` and `ReloadPlugin{currentTarget(), cursor_.fxSlot, true}`.
  - In `MixerPane`: render the 8-slot FX inspector column on the right for `selectedStrip_`, highlighting `cursor_.fxSlot`. Clicking the bypass LED dispatches `ToggleFxBypass`; clicking the slot body syncs `cursor_.fxSlot` and dispatches `OpenPluginEditor`; right-clicking opens a `juce::PopupMenu` (Open GUI / Toggle Bypass / Move Up / Move Down / Remove).

### 5. Piano Roll Audition, Mouse Drag/Resize, Right-Click Delete, and Visual/Normal Ergonomics
- **Decision**:
  - **Audition**: Add a lightweight audition auto-release queue in `WorkspaceComponent` (or `PianoRollPane` callback) using the existing 30 Hz `Timer` (e.g., `~180 ms` duration, 6 ticks at 30 Hz) that dispatches `cmd::TriggerLiveNote{ch, midiNote, vel, true}` immediately and schedules `cmd::TriggerLiveNote{ch, midiNote, 0.0f, false}` on expiry (re-triggering the same `(ch, midiNote)` extends the expiry; `AllNotesOff` clears pending releases). Trigger audition on: (a) clicking `keyStrip`, (b) placing a note via mouse click or keyboard `Enter`/`Space`, and (c) transposing a note/selection via `K`/`J`/`Ctrl-k`/`Ctrl-j`.
  - **Mouse Drag/Resize/Right-Click**:
    - Add `cmd::MovePianoRollNote{ int channel; uint32_t noteId; int64_t newStartTick; int newMidiNote; }` (undoable, delegates to existing `PianoRollClip::moveNoteById`).
    - On `PianoRollPane::mouseDown`:
      - Ruler hit → `cmd::SetPlayheadTick`.
      - `keyStrip` hit → audition pitch + sync `cursor_.midiNote`.
      - Right-click on existing note → delete that note via `cmd::DeletePianoRollNoteById` (or `TogglePianoRollNote` at note's `startTick` & `midiNote`).
      - Left-click on existing note within `6 px` of its right edge → begin resize drag (preview duration, commit `cmd::ResizeNote` on `mouseUp`).
      - Left-click on existing note body → begin move drag (`4 px` threshold, grab-offset preservation, commit `cmd::MovePianoRollNote` on `mouseUp`).
      - Left-click on empty grid → place note (`cmd::TogglePianoRollNote`) + audition.
  - **Piano Roll Vim Ergonomics (#12)**:
    - `VISUAL` `K`/`J` (`[count]K`/`J`, semitones) and `Ctrl-k`/`Ctrl-j` (`±12` semitones): stay in `InputMode::Visual`, shift `visual_.anchorMidiNote`, `visual_.endMidiNote`, and `cursor_.midiNote` by the applied semitone delta (clamped `[0, 127]`) so repeated transposes keep targeting the moved notes.
    - `NORMAL` `[count]K`/`J`: transpose the note overlapping `(cursor_.noteTick, cursor_.midiNote)` by `±count` semitones (and follow `cursor_.midiNote`).
    - `VISUAL` `[count]-` / `[count]=` (or `+`): add `cmd::NudgePianoRollVelocityRange{ channel, minTick, maxTick, minMidiNote, maxMidiNote, delta }` (stays in `VISUAL` mode).
    - `]c` / `[c`: add pending bracket prefix (`bracketPrefix_` = `']'` or `'['`) in `ModalInputRouter`; when `focusedPane_ == FocusedPane::PianoRoll`, `]c` increments `cursor_.channel` (clamped) and `[c` decrements `cursor_.channel`, emitting `cmd::MoveCursor`.

### 6. Overlap Delete (`x` in `Normal` Mode) & Pattern Clip Default Length
- **Decision**:
  - **Overlap Delete**: Add `cmd::DeleteNoteAtCursor{ int channel; int64_t tick; int midiNote; }` and `cmd::DeleteClipAtCursor{ int trackIndex; int64_t tick; }` (or overload `DeletePianoRollRange`/`DeletePlaylistRange`? Dedicated commands are cleaner and preserve exact `Visual` range semantics where `noteInRect` checks `startTick` within `[minTick, maxTick]`). In `ProjectState::applyCommand`:
    - `DeleteNoteAtCursor` calls `findNoteAt(c.tick, c.midiNote)` and `removeNoteById(note->id)` (with fallback to clearing an active step-note at pitch 60 if no authored note exists).
    - `DeleteClipAtCursor` calls `playlist_.findClipAt(c.trackIndex, c.tick)` and `playlist_.removeClipById(clip->id)`.
  - **Pattern Clip Stamping**: In `ProjectState::applyCommand(cmd::TogglePlaylistClip)`: when `c.durationTicks <= 0` (new sentinel for "use active pattern length"), compute `patterns_[patIdx].lengthSteps * kTicksPerSixteenth`. Update `ModalInputRouter` (`Enter` in Playlist) and `PlaylistPane::simulateClipClick` to pass `durationTicks = 0` so newly stamped Pattern clips always match the active pattern's actual length (e.g., 2 bars for a 32-step pattern even when Playlist snap is 1 bar). Explicit positive durations (e.g., `:clip pat 1 1 1 4` or legacy tests passing explicit `durationTicks`) remain unchanged.

### 7. Undo Coalescing on Continuous Mouse Drags
- **Decision**: Add an explicit, minimal undo-transaction seam on `ProjectState`:
  - `void beginUndoTransaction()`: if not already in a transaction, captures `pendingTransactionSnapshot_ = captureSnapshot()`, sets `inUndoTransaction_ = true`, `transactionMutated_ = false`.
  - `void commitUndoTransaction()`: if `inUndoTransaction_`, clears the flag; if `transactionMutated_` and `pendingTransactionSnapshot_.has_value()`, pushes `*pendingTransactionSnapshot_` once onto `undoStack_` and clears `pendingTransactionSnapshot_`.
  - `void cancelUndoTransaction()`: clears flags/snapshot without pushing.
  - Inside `ProjectState::applyCommand(cmd)`: when `isUndoableCommand(cmd)` is true: if `inUndoTransaction_`, set `transactionMutated_ = true` and **skip** `undoStack_.pushUndo(captureSnapshot())`; otherwise push as before.
  - Wire `MixerPane` (fader drag `mouseDown` -> `beginUndoTransaction`, `mouseDrag` -> live `SetFaderDb`, `mouseUp` -> `commitUndoTransaction`) and `TransportBar` (BPM drag `mouseDown` -> `beginUndoTransaction`, `mouseDrag` -> live `SetBpm`, `mouseUp` -> `commitUndoTransaction`) via a lightweight callback or `cmd::BeginUndoTransaction` / `cmd::CommitUndoTransaction` commands (non-undoable control commands in `ProjectCommand` — using commands keeps `MixerPane` and `TransportBar` completely decoupled from `ProjectState*`!).
- **Alternatives Considered**: Time-based coalescing inside `UndoStack`. Rejected because time-based heuristics are flaky in deterministic unit tests and don't eliminate the expensive `captureSnapshot()` (plugin `saveStateBytes()`) calls during `mouseDrag`.

### 8. Center-Stack `Ctrl-w j`/`k`, Fuzzy Palette, `showcmd`, Arrows, and `gg`/`G`
- **Decision**:
  - **`Ctrl-w j`/`k`**: Build `std::vector<FocusedPane> centerStack = { FocusedPane::ChannelRack };` append `PianoRoll` if `ctx.pianoRollVisible`, append `Playlist` if `ctx.playlistVisible`. Find `focusedPane_` in `centerStack`; `j` steps forward (clamped at end), `k` steps backward (clamped at start). If `focusedPane_` is not in `centerStack` (e.g., `Browser` or `Mixer`), `j` jumps to the last visible center pane (or `ChannelRack`) and `k` jumps to `ChannelRack`.
  - **Fuzzy Palette (`/`)**:
    - Fix `StatuslineBar::updateViewState` to store `fuzzyQuery_ = router.fuzzyQuery()` and render `"/ " + fuzzyQuery_` in `InputMode::FuzzyPalette`.
    - In `FuzzyPaletteOverlay`: call `setInterceptsMouseClicks(true, false)`, implement `mouseMove` (hover highlights row) and `mouseDown` (click activates row via `onActivate_`), and add `simulateRowClick(int row)` for headless testing.
    - In `WorkspaceComponent::rebuildFuzzyEntries()`: add missing Playlist/Pattern/Export/Recording actions (`toggle_playlist`, `toggle_transport_mode`, `clone_pattern`, `next_pattern`, `prev_pattern`, `toggle_recording`, `export_wav`).
    - In `WorkspaceComponent::executeFuzzyEntry()`: handle `"param:"` entries by calling `router_.openCommandBarWithText("param " + std::to_string(ch + 1) + " 0 " + paramName + " ")` (a small helper on `ModalInputRouter`) instead of closing silently.
  - **Arrow keys**: Add `isLeft` and `isRight` booleans to `KeyInput`. In `WorkspaceComponent::keyPressed`, populate `isLeft`/`isRight`/`isUp`/`isDown`. In `ModalInputRouter::handleKey`, outside modals (`CommandBar`, `FuzzyPalette`, `SamplePicker`, `PlayQwerty`), map `isLeft -> 'h'`, `isRight -> 'l'`, `isUp -> 'k'`, `isDown -> 'j'`.
  - **`showcmd` prefix**: Expose `pendingOperatorString()` on `ModalInputRouter` returning `"Ctrl-w"`, `"g"`, `"]"`, or `"["` when pending, and display it alongside `pendingCount_` in `StatuslineBar`.
  - **`gg` / `G`**: In `handleNormal` (`gPrefixPending_` + `'g'`): jump to top (`channel = 0`, `playlistTrack = 0`, `midiNote = 127` or highest note, `browserIndex = 0`, `fxSlot = 0`). `G` (or `<count>G`): jump to bottom (`numChannels - 1`, `kMaxPlaylistTracks - 1`, `midiNote = 0` or lowest note, `browserItemCount - 1`, `kMaxFxSlotsPerInsert - 1`, or 1-based `<count> - 1` when count is given).

## Verification & Testability Strategy

| Layer | Seam / Harness | What Is Verified |
| :--- | :--- | :--- |
| **Pure Unit Tests** | `PlaylistViewport`, `PlaylistGridGeometry`, `PianoRollViewport`, `PianoRollGridGeometry`, `HeldKeyTracker`, `TransportClock::seekToTick`, `UndoStack` transaction coalescing | Scroll/zoom clamping across 16 tracks × 256 bars, 6 px right-edge hit test, OS key-repeat dedup & release, exact tick seek & step boundary alignment, single undo entry per drag |
| **Router & Model Integration** | `ModalInputRouter` + `ProjectState` (`test_vim_router.cpp`, `test_piano_roll.cpp`, `test_playlist.cpp`, `test_engine_and_state.cpp`, `test_fuzzy_palette.cpp`) | Overlap `x` delete, Pattern clip active-length stamping, Mixer FX `1`–`8`/`Ctrl-j`/`k`/`b`/`x`/`J`/`K`/`go`/`gr`, PR `VISUAL` stay-in-mode transpose + counts + velocity nudge + `]c`/`[c`, `Ctrl-w j`/`k` center stack, arrow keys, `gg`/`G`, `g<Space>`, `"param:"` Command Bar prefill, `ReorderMixerFx` |
| **Offscreen UI Smoke Tests** | `WorkspaceComponent` headless (`test_ui_smoke.cpp`, zero X11 windows) | `PlaylistPane` scroll/zoom + ruler click + scrolled DnD/clip drag, `PianoRollPane` audition + drag move/resize + right-click delete + ruler click, `MixerPane` 8-slot FX click/bypass + fader drag undo coalescing, `ChannelRackPane` vertical scroll + scrolled step click, `TransportBar` BPM drag undo coalescing, `FuzzyPaletteOverlay` mouse click + `StatuslineBar` `fuzzyQuery` & `showcmd` |
| **Headless System Soak & Golden Regression** | `HeadlessSessionRunner` (`test_system_soak.cpp`, `test_phase3_soak.cpp`, `test_golden_regression.cpp`, `test_phase3_golden.cpp`) | Repeated `SetPlayheadTick` seeks during playback, FX slot reordering during active audio, zero NaN/Inf, golden renders unchanged |
| **4-Preset Sanitizer Matrix** | `build` (default), `build-asan` (ASan+UBSan), `build-tsan` (TSan), `build-rtsan` (RTSan) | Full `ctest --output-on-failure` across all 4 presets; confirms zero RT allocations/locks on `SetPlayheadTick` and live audition |

## Risks / Trade-offs

- **[Mixer `1`–`8` vs. Numeric Count Prefix]** → Binding bare `1`–`8` in `FocusedPane::Mixer` selects `cursor_.fxSlot` (`0..7`) immediately for instant FL-style FX slot access, which means numeric count prefixes starting with `1`–`8` are not accumulated in the Mixer pane. *Mitigation*: `Ctrl-j`/`Ctrl-k` also navigate FX slots, repeated `j`/`k`/`-`/`=`/`[`/`]` remain fast, and exact dB/pan values are available via `:vol`/`:pan`. (If numeric counts in Mixer are ever prioritized over 1-key slot jump, switching to `g1`..`g8` is a 3-line router change.)
- **[Piano Roll Audition Release Timing]** → Using the 30 Hz UI timer (`~180 ms` auto-release) means audition note-offs have ~33 ms jitter, which is imperceptible for preview auditioning and requires zero new audio-thread timers. *Mitigation*: Re-triggering the same note refreshes the timer and `Esc`/`AllNotesOff` clears all pending releases immediately.
- **[Undo Transaction Left Open if `mouseUp` Lost]** → If focus loss or an OS modal interrupts a drag before `mouseUp`, an open undo transaction could swallow subsequent edits. *Mitigation*: Automatically commit any open transaction on `focusLost` or when a non-drag undoable command arrives (i.e., `ProjectState` only coalesces commands matching the active drag command kind, auto-committing if a different undoable command type is dispatched).
- **[Overlap `x` Delete vs. Existing Exact-Match Tests]** → Existing tests that delete a note/clip while the cursor is at `startTick` continue to pass because `startTick` is always inside `[startTick, startTick + durationTicks)`. `Visual` mode `d`/`x` continues to use `deleteRange`.
