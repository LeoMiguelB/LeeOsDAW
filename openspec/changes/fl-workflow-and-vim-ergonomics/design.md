# Design

## Context

See `proposal.md` for motivation and scope. Existing LeeOsDAW code already keeps pure domain logic in `leeos_engine` (`PianoRollClip`, `PlaylistModel`, `CommandParser`, `ModalInputRouter`, `ProjectState`, `TransportClock`, `AudioEngine`) decoupled from JUCE UI panes in `leeos_ui` (`TransportBar`, `ChannelRackPane`, `PianoRollPane`, `PlaylistPane`, `WorkspaceComponent`). This change adds small, deterministic pure-C++20 seams for grid snap and pane layout so every new behavior is unit-testable without a display server or audio device.

## Goals / Non-Goals

**Goals:**
- Match FL Studio's Stop-and-rewind (`Space`) vs. Pause-in-place (`Ctrl+Space`) transport model and Channel Rack Piano Roll mini-preview feel.
- Keep all geometry (`PaneLayout`), snap resolution (`GridSnap`), and bulk-resize mutations (`PianoRollClip::resizeRange`, `PlaylistModel::resizeRange`) pure C++20 inside `leeos_engine`.
- Support Vim-native `0`/`^`/`$`, `Ctrl-w <>+-=`, `gs`, `gv`, `R`, and Visual `<`/`>` seamlessly alongside mouse splitters and clicks.
- Keep `.leeos` v2 JSON schema backwards-compatible (zero breaking changes).

**Non-Goals:**
- Persisting pane splitter ratios inside `.leeos` project files (kept as workspace UI session state for now).
- Piano Roll ghost notes, metronome click synthesis, or loop-region markers (discussed as optional future changes).
- Changing `AudioEngine` DSP math, Mixer DAG routing, or V2 plugin sandbox IPC.

## Architecture

### Pure-Model Seams & Data Flow

```mermaid
flowchart LR
    subgraph Input["Input Sources"]
        Keys["Vim Keystrokes<br/>Space / Ctrl+Space / 0 / ^ / $<br/>Ctrl-w &lt;&gt;+-= / gs / gv / R / &lt;&gt;"]
        Mouse["Mouse Events<br/>Splitters / Stop / Pause<br/>PR Mini-Preview Click"]
    end

    subgraph Pure["leeos_engine (Pure C++20, Headless Testable)"]
        GS["GridSnap<br/>(bar..1/32, 1/3, 1/6, none)"]
        PL["PaneLayout<br/>(Ratios, Bounds, Splitter Hit-Test)"]
        MIR["ModalInputRouter<br/>(Normal / Visual / Command)"]
        PS["ProjectState<br/>(UndoStack + Dispatch)"]
        PR["PianoRollClip::resizeRange<br/>PlaylistModel::resizeRange"]
        AE["AudioEngine + TransportClock<br/>(Stop Rewind vs Pause Hold)"]
    end

    subgraph UI["leeos_ui (Offscreen Testable)"]
        TB["TransportBar<br/>(PLAY/STOP, PAUSE, Snap)"]
        CR["ChannelRackPane<br/>(Auto PR Mini-Preview)"]
        WIN["WorkspaceComponent<br/>(Draggable Splitters)"]
    end

    Keys --> MIR
    MIR --> PS
    MIR --> PL
    MIR --> GS
    Mouse --> WIN
    WIN --> PL
    Mouse --> PS
    PS --> PR
    PS --> AE
    GS --> TB
    AE --> TB
    PR --> CR
```

### FL-Style Transport State Machine (`Space` vs. `Ctrl+Space`)

```mermaid
stateDiagram-v2
    [*] --> StoppedAtStart
    StoppedAtStart --> Playing : "Space or Ctrl+Space"
    Playing --> StoppedAtStart : "Space (AllNotesOff + Reset Tick 0)"
    Playing --> PausedInPlace : "Ctrl+Space (AllNotesOff + Keep Tick)"
    PausedInPlace --> Playing : "Ctrl+Space or Space (Resume at Held Tick)"
    PausedInPlace --> StoppedAtStart : "Stop Button / :stop"
```

## Decisions

### 1. Transport Stop-and-Rewind vs. Pause-in-Place
- **Decision:** Keep `cmd::TogglePlay` explicitly semantic or add `cmd::TogglePause` (with `AudioCommandType::SetTransportPlaying` already carrying `boolValue1 = playing`, `boolValue2 = resetToStart`).
  - `Space` when stopped -> play from current tick (tick `0` if stopped cleanly, or held tick if paused). `Space` when playing -> stop, send `AllNotesOff`, reset `TransportClock` to `0`, and immediately reset `EngineTelemetry` (`playheadTick = 0`, `currentBar = 1`, `currentBeat = 1`, `currentStep = 0`).
  - `Ctrl+Space` when playing -> pause, send `AllNotesOff`, keep `TransportClock` tick intact. `Ctrl+Space` when paused/stopped -> resume from current tick.
  - Also clear active Piano Roll / MIDI voices (`AllNotesOff`) on both Stop and Pause so sustained notes never hang.
- **Alternative considered:** Making `Space` always rewind even from Pause (rejected because FL's flow pauses with `Ctrl+Space`, resumes in place with `Ctrl+Space` or `Space`, and rewinds when stopping active playback with `Space`).

### 2. `GridSnap` Tick Table (`src/model/GridSnap.h`)
- **Decision:** Define a single enum `GridSnap` in pure C++20 with separate active values stored in `ProjectState` / `GridContext`: `pianoRollSnap` (default `Sixteenth` = `240` ticks) and `playlistSnap` (default `Bar` = `3840` ticks).

| Token | Enum | Ticks (`kPpqn = 960`) | Keyboard Move / Resize Step |
| :--- | :--- | :--- | :--- |
| `bar` | `GridSnap::Bar` | `3840` | `3840` |
| `1/2` | `GridSnap::Half` | `1920` | `1920` |
| `1/4` | `GridSnap::Quarter` | `960` | `960` |
| `1/8` | `GridSnap::Eighth` | `480` | `480` |
| `1/16` | `GridSnap::Sixteenth` | `240` | `240` |
| `1/32` | `GridSnap::ThirtySecond` | `120` | `120` |
| `1/3` | `GridSnap::TripletQuarter` | `640` | `640` |
| `1/6` | `GridSnap::TripletEighth` | `320` | `320` |
| `none` | `GridSnap::None` | `0` (display) | `15` micro-step |

- **Rationale:** Matches 960 PPQN exact integers with zero floating-point drift (triplet divisions `960 * 2 / 3 = 640`, `960 / 3 = 320` are exact integers!).

### 3. `PaneLayout` Pure Geometry Seam (`src/model/PaneLayout.h/.cpp`)
- **Decision:** Isolate all split ratios (`browserRatio`, `leftPaneRatio`, `rackPrSplitRatio`, `rackPlSplitRatio`, `prPlSplitRatio`), clamping minimums (`kMinBrowserRatio = 0.12`, `kMinLeftRatio = 0.25`, `kMaxLeftRatio = 0.80`, `kMinRowRatio = 0.18`), rectangle computation (`computeRects(width, height, browserVisible, prVisible, plVisible)`), splitter bar hit-testing (`hitTestSplitter(x, y)`), drag updates (`dragSplitter(id, x, y)`), and keyboard nudges (`adjustWidth(delta)`, `adjustHeight(focusedPane, delta)`, `equalize()`) in pure C++20 with zero JUCE dependency.
- **Rationale:** Makes pane resizing and edge clamping 100% unit-testable headlessly without opening a window, while keeping `WorkspaceComponent::resized()` and mouse dragging trivial wrappers.

### 4. Visual-Mode Bulk Resize Stays in `VISUAL` Mode
- **Decision:** Pressing `[count]>` or `[count]<` in `VISUAL` mode dispatches `cmd::ResizePianoRollRange` or `cmd::ResizePlaylistRange` and intentionally leaves `mode_ = InputMode::Visual` and the selection bounds intact.
- **Rationale:** Lets users tap `>` repeatedly to audition/eyeball note lengths on chords without re-selecting the chord after every press. Minimum duration clamps to `1` tick (Piano Roll) and `240` ticks (Playlist).

### 5. `0` / `^` / `$` Start & End Motions
- **Decision:** In `handleNormal` and `handleVisual`:
  - `0` extends `pendingCount_` if `pendingCount_ > 0`; otherwise jumps to start (`step = 0`, `noteTick = 0`, `playlistTick = 0`, `mixerStrip = 0`, `browserIndex = 0`).
  - `^` always jumps to start.
  - `$` jumps to end (`patternLength - 1`, last grid-aligned tick `< patternLength * 240`, max of `songEndTick` or `kVisibleBars * kTicksPerBar - plSnap` snapped to grid, `kNumMixerInserts` = `16`, `browserItemCount - 1`).
  - In `VISUAL` mode, the jump updates both `cursor_` and the active `visual_` endpoint.

### 6. Channel Rename Prefill (`R` and `:rename`)
- **Decision:** Normal-mode `R` emits a router state transition into `InputMode::CommandBar` with `commandBuffer_ = "rename " + std::to_string(cursor_.channel + 1) + " "` (no modal dialog popup). `CommandParser` accepts `:rename <ch> <name>` (1-based) and `:rename <name>` (targets focused channel via `useFocusedTarget = true`). Renames are undoable and persist in the existing `.leeos` v2 `name` field.

### 7. Channel Rack Piano Roll Mini-Preview
- **Decision:** Add a `bool showStepViewOverride = false;` per workspace (or per `ProjectState`) toggled by `:stepview` / `gv`. When a channel has `!ch.pianoRoll.empty()` and override is off, `ChannelRackPane` draws a mini preview rectangle in place of the step grid:
  - Vertical pitch range spans `[minMidi - 2, maxMidi + 2]` (minimum 12-semitone span so single-note melodies still center cleanly).
  - Horizontal axis spans `[0, patternLength * kTicksPerSixteenth]`, with faint beat dividers, filled rounded note bars, subtle slide-note highlight, and live playhead line when playing.
  - Clicking anywhere inside that preview rectangle (or pressing `Enter` on that row in `ChannelRack`) opens the Piano Roll (if hidden) and switches keyboard focus to `FocusedPane::PianoRoll` for that channel.

## Testability & Verification Matrix

| Layer | Boundary / Harness | What Is Verified |
| :--- | :--- | :--- |
| Unit (`leeos_tests`) | `GridSnap`, `PaneLayout`, `PianoRollClip::resizeRange`, `PlaylistModel::resizeRange` | Exact 960 PPQN tick table, triplet math, splitter clamping/equalize/hit-test, multi-note prolong/clamp |
| Unit / Fuzz | `CommandParser`, `ModalInputRouter` (100k-keystroke fuzz) | `:snap`, `:rename`, `:stepview`, `gs`, `gv`, `R`, `0`/`^`/`$`, `Ctrl-w <>+-=`, Visual `<`/`>` staying in Visual, `10l` count vs `0` start jump |
| Engine / State | `AudioEngine`, `TransportClock`, `ProjectState` | `Space` Stop resets tick `0` + telemetry `1:1:1` + `AllNotesOff`; `Ctrl+Space` pauses in place and resumes cleanly; undoable `:rename` persists across `.leeos` v2 save/load |
| Offscreen UI Smoke | `WorkspaceComponent` (`1280x720`, zero real X11 window) | Transport Bar snap + Pause/Stop, draggable splitter resize + `Ctrl-w =`, Channel Rack mini-preview rendering & click-to-Piano-Roll, `gv`/`:stepview` toggle |
| Golden Regression | Phase 1, 2, 3 golden binary fixtures | Zero audio regression (`< 1e-6f`) across existing golden fixtures and soak tests |
| Sanitizer Matrix | `default`, `radsan`, `asan-ubsan`, `tsan` | Zero RT violations, zero races, zero UB/leaks in all new code (noting pre-existing Test #42 libX11 LSan behavior) |

## Risks / Trade-offs

- **Existing tests expecting `Space` to pause without rewind** → Audit any existing test dispatching `cmd::TogglePlay` when expecting pause-in-place; keep `cmd::TogglePlay` as Stop-and-rewind when stopping (or update specific UI/router tests) while verifying golden tests remain bit-exact.
- **`0` key collision with numeric counts** → Only treat `0` as start-jump when `pendingCount_ == 0`; cover `10l` vs `0` in `test_vim_router.cpp`.
- **Single-key `R` conflict** → Check `ModalInputRouter.cpp` confirms `R` is currently unbound in Normal mode (`r` is only used after `g` for `gr` reload).
- **Mini-preview click vs. step click parity** → Use a shared helper `ChannelRackPane::simulateMiniPreviewClick(int ch)` calling the same dispatch path as `mouseDown`, keeping offscreen UI tests deterministic.
- **Splitter drag ergonomics on narrow windows** → Enforce minimum pixel widths/heights on top of clamped ratios in `PaneLayout::computeRects()`.
