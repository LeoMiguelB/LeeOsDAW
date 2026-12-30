# Proposal

## Why

Several high-frequency daily-driver workflows in LeeOsDAW currently have friction or subtle correctness bugs: users lack a direct mouse/keyboard picker to add FX or Instrument plugins from the Mixer and Channel Rack, starting playback from the Playlist stays stuck in `PAT` mode (and slicing with `S` can reset the playhead to tick `0` on mode switch), zoomed-in Playlist audio waveforms and automation curves compress into the visible viewport rather than aligning with their real timeline positions, overriding an `[AUDIO]` Channel Rack row with a new sample fails to update linked Playlist audio clips, `INSERT` mode (`i`) on the Playlist leaks edits into the Channel Rack, and precision navigation/grabbing lacks a smooth speed-up multiplier without abandoning fine grid steps.

## What Changes

1. **FX & Instrument Plugin Picker (`MixerPane` & `ChannelRackPane`)**:
   - Clicking an empty FX slot in `MixerPane`, right-clicking any FX slot and selecting **Add FX Plugin...**, or pressing `a` (or `Enter` on an empty FX slot) in Mixer Normal mode opens the floating Fuzzy Palette pre-filtered to **Effect** plugins with format badges (`CLAP`/`VST3`/`LV2`); confirming appends the chosen FX plugin to the focused Mixer strip.
   - Pressing `a` in Channel Rack Normal mode or right-clicking a Channel Rack label and selecting **Load Instrument Plugin...** opens the floating Fuzzy Palette pre-filtered to **Instrument** plugins; confirming loads the instrument onto the focused channel (or appends a new channel if the rack is empty).
2. **Window-Aware Transport Mode (`PAT` <-> `SONG`)**:
   - Starting playback from stopped (`Space` / `TogglePlay` or `Ctrl+Space` / `TogglePause` when `!isPlaying_`) automatically selects `TransportMode::Song` when `focusedPane_ == FocusedPane::Playlist`, selects `TransportMode::Pattern` when `focusedPane_ == FocusedPane::ChannelRack` or `FocusedPane::PianoRoll`, and preserves the current mode when `focusedPane_ == FocusedPane::Mixer` or `FocusedPane::Browser`. Explicit `Ctrl-t` / `:mode` switching continues to work at any time.
3. **Zoom-Accurate Waveform & Automation Curve Rendering + Visual Audio Cutting**:
   - Fix `PlaylistPane::paint` clip rendering so Audio waveform peaks and Automation breakpoint curves are laid out in unclipped `(fullX, fullW)` timeline coordinates clipped to the visible rounded clip rect via `g.saveState()` / `g.reduceClipRegion(...)`, eliminating viewport compression when zoomed in and ensuring exact visual transient alignment for `S` slicing.
   - Verify and regression-test `PlaylistModel::sliceClipAt` sample-offset and 64-bin windowed-peak accuracy across zoom levels.
4. **Playhead Preservation After Cut (`S`)**:
   - Ensure `AudioCommandType::SetTransportMode` supports preserving the playhead tick on window-aware auto-switches (instead of unconditionally calling `clock_.reset()`), so slicing a clip while stopped sets the playhead to `sliceTick` and pressing `Space` or `Ctrl+Space` from the Playlist starts `SONG` playback from exact `sliceTick` rather than tick `0`.
5. **Overriding an `[AUDIO]` Channel Row With a One-Shot Sample**:
   - Update `ProjectState::pollSampleLoader()` so loading a new sample onto a `ChannelKind::AudioClip` channel updates `linkedAudioSamplePath`, updates channel `name` from the new file stem, updates all linked `PlaylistClip`s (`samplePath`, `sample`, `label`, `sourceOffsetSamples = 0`, recomputed 64-bin `waveformPeaks`, and updated `durationTicks` unless manually edited/stretched), and calls `rebuildAndPushPlaylistPlan()`.
6. **Window-Aware `INSERT` Mode (`i`) on Playlist**:
   - Add an explicit `FocusedPane::Playlist` branch in `ModalInputRouter::handleInsertStep` (`h`/`l` move by `plSnap`, `j`/`k` move tracks, `Space`/`Enter` toggles/places the active Pattern clip at cursor and advances right by `plSnap`, `x` deletes the clip at cursor) and restrict Channel Rack step insertion strictly to `FocusedPane::ChannelRack`.
7. **Smooth Movement Speed-Up (`1x` / `4x` / `8x` + Momentary `Alt+h/j/k/l`)**:
   - Add a persistent **Speed Multiplier** (`1x` -> `4x` -> `8x`) cycled with `f` in Normal, Visual, and `PlaylistGrab` modes (displayed in `StatuslineBar` as `SPD 4x` / `SPD 8x` whenever `> 1x`), plus momentary `Alt+h/l/j/k` (`4x` while held without toggling), smoothly scaling directional motion in Playlist/Piano Roll (`h`/`l`), Mixer (`j`/`k` fader nudges: `0.5 dB` -> `2.0 dB` -> `4.0 dB`), and `PlaylistGrab` (`t`/`r`/`M`) while retaining `1x` precision on demand.
8. **Documentation Parity**:
   - Update both `docs/wiki/` (`Mixer-and-Signal-Flow.md`, `Plugins-and-Workflow.md`, `Modes-and-Keybindings.md`, `Playlist-and-Arrangement.md`) and task-based docs (`docs/workflows/mix-and-route.md`, `docs/workflows/use-plugins.md`, `docs/workflows/arrange-playlist.md`, `docs/index.md`, `docs/keywords.md`) plus `README.md` links.

## Capabilities

### New Capabilities
<!-- None — all changes extend or refine existing capabilities. -->

### Modified Capabilities
- `plugin-hosting`: Add pre-filtered Effect and Instrument plugin picker entry points from Mixer FX slots and Channel Rack rows with format badges (`CLAP`/`VST3`/`LV2`) in the Fuzzy Palette.
- `audio-engine`: Add window-aware `PAT` <-> `SONG` transport mode selection on start-from-stopped and playhead-preserving mode switches so post-slice `S` playback starts at exact `sliceTick`.
- `playlist-arrangement`: Render Audio clip waveforms and Automation curves in unclipped timeline coordinates clipped to the visible clip rect, preserve exact visual/audio slice alignment across zoom levels, and start Song playback at `sliceTick` after `S`.
- `channel-rack`: Propagate sample reloads on `ChannelKind::AudioClip` rows to all linked Playlist audio clips and push the rebuilt playlist plan to the engine.
- `vim-workspace`: Make `INSERT` mode (`i`) window-aware for Playlist clip placement and add smooth movement speed scaling (`f` `1x`/`4x`/`8x` toggle + momentary `Alt+h/j/k/l`) with `StatuslineBar` readout.

## Impact

- **Model & Input (`src/model/`)**: `ProjectCommand.h` (`KeyInput::alt`, `FuzzyPaletteFilter`, `OpenFuzzyPalette` filter field), `FuzzyPalette.h/.cpp` (format badge detail & filter support), `ModalInputRouter.h/.cpp` (`speedMultiplier_`, `f` cycling, `Alt+h/j/k/l`, Playlist `handleInsertStep`, Mixer `a`/`Enter` on empty FX slot, Channel Rack `a`), `ProjectState.h/.cpp` (`TogglePlay`/`TogglePause` window-aware mode switch with playhead preservation, `pollSampleLoader` `[AUDIO]` clip propagation, `fuzzyPaletteFilter_`).
- **Audio Engine (`src/engine/`)**: `AudioEngine.cpp` (`SetTransportMode` honoring `preservePlayhead` flag in `cmd.boolValue1` so auto-switch does not wipe `sliceTick`).
- **UI (`src/ui/`)**: `PlaylistPane.cpp` (unclipped `fullX`/`fullW` waveform & automation rendering with graphics clip region), `MixerPane.h/.cpp` (empty FX slot click -> Effect picker, FX slot right-click -> "Add FX Plugin..."), `ChannelRackPane.cpp` (label right-click -> "Load Instrument Plugin..."), `FuzzyPaletteOverlay.h/.cpp` (format badge rendering), `StatuslineBar.h/.cpp` (`SPD 4x`/`SPD 8x` indicator), `WorkspaceComponent.h/.cpp` (`isAltDown()` forwarding, pre-filtered `rebuildFuzzyEntries()`, empty-rack instrument append).
- **Tests (`tests/`)**: Unit, integration, and offscreen JUCE UI smoke tests (zero real X11 windows) plus 4-preset sanitizer verification (`dev-debug`, `dev-asan-ubsan`, `dev-tsan`, `dev-release`).
- **Documentation (`docs/`, `docs/wiki/`, `README.md`)**: Synchronized updates across deep-reference wiki pages and task-based workflow docs.
