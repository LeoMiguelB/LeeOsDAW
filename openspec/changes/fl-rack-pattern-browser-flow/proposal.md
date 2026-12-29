# Proposal

## Why

Following Pass 1 (`fl-vim-daily-driver-fixes`), daily FL Studio + Vim beatmaking still hits major friction in four core workflows: the Transport Bar pattern badge is read-only and lacks Vim `]p`/`[p` pattern cycling; channels cannot be deleted, cloned, or reordered without breaking cross-pattern data; the Channel Rack lacks FL-style drag-to-paint/erase steps, label audition, insert-badge cycling, and sample/pitch info; and the docked Browser (`gb`) immediately overwrites the active channel on single-click without audition, scrolling, or folder navigation. Fixing these in one cohesive pass completes the Rack, Pattern, and Browser ergonomic loop.

## What Changes

- **Interactive Pattern Selector & Vim Pattern Switching (P1 #9)**:
  - Make `TransportBar`'s pattern selector (`patRect`) interactive: left-click and mouse-wheel cycle live (non-tombstoned) patterns; right-click or Shift-click opens a pattern menu with **New Pattern**, **Clone Pattern**, **Rename Pattern...** (prefills `:patrename `), **Delete Pattern**, and a direct jump list of live patterns.
  - Add `cmd::CyclePattern` and `cmd::CreateNewPattern` commands.
  - Add global `NORMAL`-mode Vim bindings `]p` / `[p` (next/previous live pattern, wrapping cleanly) and `gn` (create next empty pattern), promoting `[` / `]` to a workspace-wide bracket prefix (`[[` / `]]` pan nudge, `]p` / `[p` pattern cycle, `]c` / `[c` Piano Roll channel cycle).
  - Update Fuzzy Palette (`/`) entries for **Next Pattern**, **Previous Pattern**, **New Pattern**, and **Clone Active Pattern** to use live-pattern cycling and explicit creation.
- **Channel Delete, Clone & Reorder (P1 #10)**:
  - Add undoable commands `cmd::DeleteChannel` (`:delch [ch]`), `cmd::CloneChannel` (`:clonech [ch]`), and `cmd::MoveChannel` (`:movech <from> <to>`).
  - Refuse deleting the last remaining channel with an error message and unchanged state.
  - Preserve per-channel `channelSteps` and `channelPianoRolls` alignment across all 64 patterns in `patterns_` and channel-targeted `AutomationClip`s in `playlist_`.
  - Add RT-safe `AudioCommandType::SetActiveChannelCount` and reference-checked `SampleData*` retirement in `reapTrashQueue()` so deleted, cloned, or reordered channels never leak voices, alias `IPluginNode*`, or cause use-after-free on shared samples.
  - Expose **Clone Channel**, **Move Up**, **Move Down**, and **Delete Channel** in the Channel Rack channel-label right-click context menu.
- **Channel Rack Mouse Parity & Row Info (P1 #11)**:
  - Separate per-row hit-testing into channel label, target insert badge (`M`/`I1..I16`), M/S/C buttons, and step cells / mini-preview.
  - Support left-click & drag across step cells to paint steps (using the initial toggled state) and right-click & drag across step cells to erase steps OFF, each coalesced into a single undo transaction (`BeginUndoTransaction` / `CommitUndoTransaction`); remove the fill popup from step-cell right-clicks.
  - Left-click on a channel label selects the row and triggers a brief audition (`TriggerLiveNote` with 30 Hz UI auto-release); right-click on a channel label opens the full FL-style context menu (**Open Piano Roll**, **Load Sample (`gf`)**, **Fill each 2 / 4 / 8 steps**, **Clear Steps**, **Rename**, **Clone Channel**, **Move Up / Move Down**, **Delete Channel**).
  - Left-click, right-click, and mouse-wheel on the `M`/`I1..I16` badge cycle the channel's target mixer insert.
  - Display the compact loaded sample filename stem (when no instrument plugin is hosted) and non-zero `:pitch` semitone badge (e.g., `+2st`, `-5st`) on each channel row.
- **Docked Browser (`gb`) Ergonomics & `SamplePicker` (`gf`) Polish (P1 #17)**:
  - Extract a pure C++20 `BrowserModel` supporting directory navigation (`../`, subdirectories), saved `libraryRoots()` quick-jump entries, audio files, plugins, and vertical scrolling (`scrollOffset_`).
  - Change `BrowserPane` single-click (and `Space` when Browser is focused) on audio items to **audition** via `AuditionSample` instead of overwriting the active channel; **double-click** or **`Enter`** loads audio/plugins or descends into directories; `h`/`-`/`Backspace` ascends to parent directory; `l` descends into directories.
  - Add `mouseWheelMove` scrolling to `BrowserPane` and `SamplePickerOverlay`.
  - Default `SamplePickerModel` to `SamplePickerMode::Tree` when opened with 0 configured library roots and an empty index.
  - In `SamplePickerMode::Tree`, make `l` on a directory descend while `l` on an audio file auditions it (leaving `Enter` / `Ctrl-Enter` / `Shift-Enter` as load actions).
- **Channel Rack Mini-Preview `i` / `F` / `gF` Guard (P2)**:
  - When a Channel Rack row displays its Piano Roll mini-preview (has authored Piano Roll notes and `!stepViewOverride`), pressing `i`, `F`, or `gF` preserves state and emits a clear non-blocking statusline hint directing the user to `Enter` (Piano Roll) or `gv` (Step View).

## Capabilities

### New Capabilities
<!-- None — all changes extend existing core DAW capabilities. -->

### Modified Capabilities
- `channel-rack`: Add channel delete/clone/reorder (`:delch`, `:clonech`, `:movech`), FL-style step drag-paint/erase with coalesced undo, label click audition & full right-click context menu, insert badge click/wheel cycling, row sample-stem/pitch display, and mini-preview `i`/`F`/`gF` guard.
- `playlist-arrangement`: Add interactive Transport Bar pattern selector (click/wheel cycle, right-click/Shift-click management menu), `CyclePattern` / `CreateNewPattern` commands, Vim `]p`/`[p`/`gn` and Fuzzy Palette pattern controls, and cross-pattern channel slot consistency on channel delete/clone/move.
- `vim-workspace`: Add docked Browser audition-on-click/`Space`, load-on-double-click/`Enter`, folder navigation, library roots, and scrolling; add `SamplePicker` wheel scroll, zero-root Tree default, and Tree `l` audition-on-file behavior; promote `[`/`]` bracket prefix workspace-wide; add mini-preview guard statusline feedback.
- `audio-engine`: Add RT-safe `SetActiveChannelCount` contraction for channel deletion and reference-safe `SampleData*` retirement in `TrashQ` when channels share samples across clone/move/delete operations.

## Impact

- **Engine**: `src/engine/AudioTypes.h`, `src/engine/AudioEngine.cpp`, `src/engine/SamplerVoicePool.h/.cpp` (deactivate trailing channels and clear voices safely without RT allocations).
- **Model**: `src/model/ProjectCommand.h`, `src/model/CommandParser.cpp`, `src/model/ProjectState.h/.cpp`, `src/model/ModalInputRouter.h/.cpp`, `src/model/SamplePickerModel.h/.cpp`, new `src/model/BrowserModel.h/.cpp`.
- **UI**: `src/ui/TransportBar.h/.cpp`, `src/ui/ChannelRackPane.h/.cpp`, `src/ui/BrowserPane.h/.cpp`, `src/ui/SamplePickerOverlay.h/.cpp`, `src/ui/WorkspaceComponent.h/.cpp`.
- **Tests**: Unit tests for `BrowserModel`, `SamplePickerModel`, `CommandParser`, `ModalInputRouter`, `ProjectState` channel & pattern ops, `AudioEngine` channel contraction/RT safety, and offscreen UI smoke tests for `TransportBar`, `ChannelRackPane`, `BrowserPane`, `SamplePickerOverlay`, and `WorkspaceComponent`.
- **Docs**: Update BOTH `docs/wiki/` AND task-based `docs/` (`docs/index.md`, `docs/keywords.md`, `docs/workflows/`) plus `README.md` links.
