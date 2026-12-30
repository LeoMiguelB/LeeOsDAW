# Proposal

## Why

Daily-driver keyboard workflows in LeeOsDAW currently hit six high-friction gaps across timeline navigation, zooming, slicing, mixer level control, and clip editing: switching grid snap leaves the cursor stranded off-grid, zooming requires a mouse wheel and stops at 4 bars in the Playlist, slicing a clip with `S` does not position the playhead for immediate auditioning, jumping across bars/beats/octaves/pages lacks consistent mid-tier motions, bare `1`–`8` FX-slot shortcuts in the Mixer intercept Vim numeric counts (breaking `20j`/`12k`), and stretching or moving Playlist clips by keyboard lacks an interactive live-preview grab workflow with atomic undo/cancel. Addressing these six cohesive improvements together makes keyboard-first arrangement, mixing, and micro-editing fast, predictable, and fully parity-aligned with mouse editing.

## What Changes

- **Snap-Change Cursor Re-Snapping**: Switching grid snap via `gs` or `:snap` to any non-`None` division rounds the active timeline cursor (`cursor_.playlistTick` in Playlist or `cursor_.noteTick` in Piano Roll) to the nearest grid line `((tick + S/2) / S) * S`, clamps within bounds, and syncs any active Visual selection endpoint. Switching *to* `GridSnap::None` preserves the exact current tick.
- **Keyboard Zoom Everywhere & Fine-Snap Playlist Grid**:
  - Add Vim `z`-prefix zoom commands (`zi` zoom in, `zo` zoom out, `z0` reset default zoom, `zf` fit song/pattern, `zz` center viewport on cursor) with `z` shown in statusline `showcmd`, plus universal `Ctrl-=` / `Ctrl-+`, `Ctrl--`, and `Ctrl-0` zoom shortcuts across Playlist and Piano Roll.
  - Extend `PlaylistViewport::kZoomBarLevels` from `{4, 8, 16, 32}` to `{1, 2, 4, 8, 16, 32}` bars, render clean sub-bar grid lines at `1/32` and `none` when zoomed in, and allow Playlist right-edge drag and clip resizing/stretching to respect fine snaps (`1/32` / `none`) instead of clamping at `240` ticks.
- **Playhead Seek to Cut Point (`S`) When Stopped**: When `S` (`SlicePlaylistClip`) succeeds while transport is stopped, seek the playhead to `sliceTick` so `Ctrl+Space` auditions immediately from the cut; when transport is playing, leave the playhead untouched to avoid live playback jumps.
- **Coarse / Mid-Tier Jumps & Visual `g`-Prefix**:
  - Add counted `H` / `L` mid-tier horizontal jumps in Normal & Visual modes: `±1 bar` (`3840` ticks) in Playlist, `±1 beat` (`960` ticks) in Piano Roll, and `±16 steps` (1 bar) in Channel Rack.
  - Add counted `Ctrl-d` / `Ctrl-u` vertical/level jumps in Normal & Visual modes: `±1 octave` (`±12` semitones) in Piano Roll, half-page scroll in Browser, Sample Picker (Fuzzy + Tree), and Channel Rack (up to 32 channels), and `±6 dB` coarse fader adjustment in Mixer.
  - Enable `g`-prefix (`gs` snap cycle, `gg` jump to top) inside Visual mode.
- **Mixer Count Bugfix & Extreme Level Shortcuts**:
  - **BREAKING** (keybinding relocation): Move Mixer direct FX slot selection from bare `1`–`8` to `g1`–`g8` so Vim numeric counts (`20j`, `12k`, `20]]`) work cleanly in the Mixer pane.
  - Add Mixer Normal-mode shortcuts: `Ctrl-d` / `Ctrl-u` (`±6 dB` coarse fader), `r` (reset fader to `0.0 dB`), `M` (drop fader to `-inf` / `-60 dB`), `<` / `>` (`±0.25` coarse pan), and `C` (reset pan to Center `0.0`).
- **Interactive Vim Playlist Grab Mode (`InputMode::PlaylistGrab`)**:
  - Introduce `InputMode::PlaylistGrab` (`GRAB` statusline badge & theme color) with `GrabKind { Move, ResizeEnd, StretchEnd }`, entered in Playlist Normal mode via `t` (Grab-Stretch Audio clip), `r` (Grab-Resize right edge; `T` toggles Trim <-> Stretch live on Audio clips), and `M` (Grab-Move across tracks & timeline).
  - Support live Vim motions (`h`/`l`, `H`/`L`, `w`/`b`/`e`, `W`/`B`, `0`/`^`/`$`, `j`/`k`/`gg`/`G` for Move, counts, and `gs` mid-grab), live statusline readouts (`[GRAB STRETCH 1.25x · 2.0b]`, `[GRAB MOVE Trk N · Bar B]`), `Enter` atomic commit (1 undo step), and `Esc` clean rollback (reverts clip + cursor without polluting the undo or redo stack). Keep `:fit <bars>` intact.
- **Workspace Cleanup**: Remove duplicate `consumePathsManagerRequest` / `consumeDirectoryPickerRequest` calls in `WorkspaceComponent.cpp`.

## Capabilities

### New Capabilities

<!-- None: all behavioral additions extend existing capabilities. -->

### Modified Capabilities

- `vim-workspace`: Add `PlaylistGrab` input mode, `z`-prefix and `Ctrl-=/+/- /0` zoom bindings, `H`/`L` and `Ctrl-d`/`Ctrl-u` coarse jumps, Visual-mode `g`-prefix, snap-change cursor re-snapping, and Mixer `g1`–`g8` count fix plus extreme level/pan shortcuts.
- `playlist-arrangement`: Extend Playlist zoom levels to `{1, 2, 4, 8, 16, 32}` bars with fine-snap sub-bar grid rendering and right-edge drag, add stopped-only playhead seek on `S` slice, and add interactive Vim Grab-Move / Grab-Resize / Grab-Stretch with atomic commit and rollback.
- `piano-roll`: Add keyboard zoom (`z`-prefix and `Ctrl-=/+/- /0`), snap-change cursor re-snapping, `H`/`L` beat jumps, `Ctrl-d`/`Ctrl-u` octave jumps, and Visual-mode `g`-prefix.

## Impact

- **Model Layer (`src/model/`)**: `ProjectCommand.h`, `ModalInputRouter.h/.cpp`, `ProjectState.h/.cpp`, `Playlist.h/.cpp`, `PianoRoll.h/.cpp`, `SamplePickerModel.h/.cpp`.
- **UI Layer (`src/ui/`)**: `Theme.h`, `StatuslineBar.cpp`, `PlaylistPane.h/.cpp`, `PianoRollPane.h/.cpp`, `BrowserPane.h/.cpp`, `ChannelRackPane.h/.cpp`, `MixerPane.h/.cpp`, `WorkspaceComponent.h/.cpp`.
- **Audio Engine / RT Safety**: Zero changes to audio-thread code paths; all zoom, cursor, grab, and undo-rollback logic runs strictly on the UI/model thread with lock-free plan publication unchanged.
- **Tests & Documentation**: New pure C++20 unit tests and headless JUCE UI smoke tests (no real X11 windows); updates to both `docs/wiki/` and task-based `docs/` (`docs/index.md`, `docs/keywords.md`, `docs/workflows/`) plus `README.md`.
