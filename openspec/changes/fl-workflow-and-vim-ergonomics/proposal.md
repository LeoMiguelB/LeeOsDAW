# Proposal

## Why

LeeOsDAW already covers core FL-style decoupled beatmaking, 960 PPQN Piano Roll editing, Song-mode Playlist arrangement, and V2 out-of-process plugin sandboxing, but several daily workflow gaps slow down composing and break muscle memory compared to FL Studio and Vim: transport `Space` pauses instead of stopping and rewinding, Channel Rack rows hide Piano Roll melodies behind raw step buttons, Piano Roll and Playlist snap grids are hardcoded, existing channels cannot be renamed, highlighted note/clip blocks cannot be bulk-prolonged, `0`/`^`/`$` line jumps are missing, and docked panes use fixed split ratios. Fixing these seven friction points together aligns playback and visual feedback with FL Studio while making modal Vim navigation and layout control complete.

## What Changes

- **FL-style Play/Stop vs. Play/Pause transport:** Rebind `Space` to Play/Stop (stopping playback, sending `AllNotesOff`, and rewinding the transport clock and telemetry to tick `0` / `1:1:1`) and bind `Ctrl+Space` to Play/Pause (halting playback while preserving the current playhead position for in-place resume). Update the Transport Bar button click behavior to match Stop-and-rewind semantics and add a dedicated Pause button.
- **Configurable timeline grid snap:** Add a pure C++20 `GridSnap` model supporting `bar` (`3840`), `1/2` (`1920`), `1/4` (`960`), `1/8` (`480`), `1/16` (`240`), `1/32` (`120`), `1/3` (`640`), `1/6` (`320`), and `none` (`15`-tick micro-step for keyboard moves/nudges, unquantized visual placement). Expose `:snap <val>` and Normal-mode `gs` cycling across Piano Roll and Playlist, updating cursor step, note/clip placement, resize, quantize, grid lines, and a Transport Bar snap readout.
- **Rename existing channel:** Add an undoable `:rename <ch> <name>` (or `:rename <name>` for the focused channel) Ex command plus a Normal-mode `R` shortcut that opens the Command Bar prefilled with `:rename <ch> `. Persists cleanly in the existing `.leeos` v2 JSON schema without schema changes.
- **Bulk prolong/shorten highlighted notes and clips:** Bind `[count]>` and `[count]<` in `VISUAL` mode inside the Piano Roll and Playlist to resize every note or clip in the selected range by `±count * snap` while remaining in `VISUAL` mode for iterative adjustments. Backed by pure `PianoRollClip::resizeRange` and `PlaylistModel::resizeRange` methods with undo support.
- **Start/end jump motions (`0`, `^`, `$`):** Bind `0` (when no pending count exists) and `^` to jump to the start, and `$` to jump to the end, in both `NORMAL` and `VISUAL` modes across all five panes (`ChannelRack`, `PianoRoll`, `Playlist`, `Mixer`, `Browser`). In `VISUAL` mode, jumps extend the active selection endpoint.
- **Resizable docked panes:** Extract split ratios and hit-testing into a pure C++20 `PaneLayout` model inside `leeos_engine`. Support draggable mouse splitters and Vim resize bindings (`Ctrl-w < / >` width, `Ctrl-w + / -` height, `Ctrl-w =` equalize) inside `WorkspaceComponent` with clamped minimum pane sizes.
- **FL-style Channel Rack Piano Roll mini-preview:** Automatically render a compact, pitch-and-time-scaled Piano Roll bar preview (plus live playhead line) on any Channel Rack row that has one or more Piano Roll notes. Clicking the preview strip or pressing `Enter` on that row opens and focuses that channel's Piano Roll, with `:stepview` / `gv` available to temporarily toggle back to the raw step-button grid.

## Capabilities

### New Capabilities
- *(None — extends existing engine, rack, piano roll, playlist, and workspace capabilities.)*

### Modified Capabilities
- `audio-engine`: Add FL-style Stop-and-rewind vs. Pause-in-place transport control semantics (Stop resets playhead to `0` / `1:1:1` and sends `AllNotesOff`; Pause preserves position for resume).
- `channel-rack`: Add undoable renaming of existing channels and automatic FL-style Piano Roll mini-preview rendering on rows containing Piano Roll notes (with click/`Enter` focus-to-Piano-Roll and `:stepview`/`gv` toggle).
- `piano-roll`: Add configurable timeline grid snap (`bar`, `1/2`, `1/4`, `1/8`, `1/16`, `1/32`, `1/3`, `1/6`, `none`) and `VISUAL`-mode bulk note duration adjustment (`[count]>` / `[count]<`).
- `playlist-arrangement`: Add configurable Playlist grid snap and `VISUAL`-mode bulk clip resize (`[count]>` / `[count]<`).
- `vim-workspace`: Add resizable docked panes (`Ctrl-w < / > / + / - / =` and mouse splitters), `0`/`^`/`$` start/end jump motions in `NORMAL` and `VISUAL` modes across all 5 panes, `:snap` / `gs`, `:rename` / `R`, `:stepview` / `gv`, and `Space` (Play/Stop) vs. `Ctrl+Space` (Play/Pause) bindings with a Transport Bar snap indicator.

## Impact

- **Engine:** `src/engine/AudioEngine.cpp` (ensure Stop/rewind emits `AllNotesOff` and updates `EngineTelemetry` immediately to tick `0`, bar `1`, beat `1`, step `0`).
- **Pure Models (`leeos_engine`):** New `src/model/GridSnap.h` and `src/model/PaneLayout.h/.cpp`; extend `PianoRoll.h/.cpp` (`resizeRange`), `Playlist.h/.cpp` (`resizeRange`), `ProjectCommand.h`, `CommandParser.cpp`, `ModalInputRouter.h/.cpp`, and `ProjectState.h/.cpp`.
- **UI (`leeos_ui`):** Update `TransportBar.h/.cpp`, `ChannelRackPane.h/.cpp`, `PianoRollPane.h/.cpp`, `PlaylistPane.h/.cpp`, and `WorkspaceComponent.h/.cpp`.
- **Tests:** Add headless unit tests for `GridSnap`, `PaneLayout`, `PianoRollClip::resizeRange`, `PlaylistModel::resizeRange`, `TransportClock`/Stop-rewind vs. Pause-resume, `CommandParser`, `ModalInputRouter` (including 100k fuzz updates), `ProjectState` rename/undo/save-load, and offscreen `WorkspaceComponent` UI smoke tests; verify Phase 1–3 golden null tests (`< 1e-6f`) and all 4 CMake sanitizer presets (`default`, `radsan`, `asan-ubsan`, `tsan`).
- **Documentation:** Update `docs/wiki/Modes-and-Keybindings.md`, `docs/wiki/Ex-Commands-Reference.md`, `docs/wiki/Piano-Roll.md`, `docs/wiki/Playlist-and-Stretch.md`, `docs/wiki/Home.md`, and `README.md` (Mermaid diagrams only, zero ASCII art).
- **Persistence Compatibility:** `.leeos` v2 JSON schema remains unchanged; channel renames save directly into the existing channel `name` field.
