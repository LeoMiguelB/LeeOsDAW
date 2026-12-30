# Tasks

## 1. FX & Instrument Plugin Picker (`MixerPane`, `ChannelRackPane`, `FuzzyPaletteOverlay`)

- [x] 1.1 Add `FuzzyPaletteFilter` (`All`, `EffectsOnly`, `InstrumentsOnly`) to `ProjectCommand.h` (`cmd::OpenFuzzyPalette`), store `fuzzyPaletteFilter_` on `ProjectState`, and add `GridContext::isMixerFxSlotOccupied` so `ModalInputRouter` can distinguish empty vs. occupied FX slots; verify compilation and unit tests for `OpenFuzzyPalette` filter propagation.
- [x] 1.2 Update `WorkspaceComponent::rebuildFuzzyEntries()` and `FuzzyPaletteOverlay::paint()` to filter entries by `EffectsOnly` / `InstrumentsOnly`, display format badges (`CLAP`/`VST3`/`LV2`) in plugin details, and auto-append a new channel when loading an instrument onto an empty rack; verify via unit + offscreen UI tests that filtered lists contain only matching plugins with format badges and `activateFuzzyPaletteSelection()` appends FX / loads instruments cleanly.
- [x] 1.3 Wire all FX & Instrument picker entry points: `MixerPane::simulateFxSlotClick()` (empty slot -> Effect picker, occupied -> editor), `MixerPane` FX right-click menu ("Add FX Plugin..."), `ChannelRackPane` label right-click menu ("Load Instrument Plugin..."), and `ModalInputRouter::handleNormal()` (`a` and `Enter`-on-empty-slot in Mixer -> Effect picker; `a` in Channel Rack -> Instrument picker); verify via `ModalInputRouter` unit tests and offscreen `MixerPane`/`ChannelRackPane` smoke tests (zero real X11 windows).
- [x] 1.4 Document all FX and Instrument plugin picker workflows in BOTH `docs/wiki/` (`Mixer-and-Signal-Flow.md`, `Plugins-and-Workflow.md`, `Modes-and-Keybindings.md`) and task-based docs (`docs/workflows/mix-and-route.md`, `docs/workflows/use-plugins.md`, `docs/index.md`, `docs/keywords.md`) plus `README.md` links; verify all cross-links and keybinding tables match the implemented behavior.

## 2. Window-Aware Transport Mode & Post-Slice (`S`) Playhead Preservation

- [x] 2.1 Update `AudioEngine::processCommandQueue()` for `AudioCommandType::SetTransportMode` so `cmd.boolValue1` (`preservePlayhead`) skips `clock_.reset()` while still silencing voices and resetting per-clip `wasPlaying`/`lastLoopIdx` playback state with zero RT allocations; verify via `AudioEngine` unit test that switching `PAT -> SONG` with `preservePlayhead = true` retains `clock_.totalTicks()`.
- [x] 2.2 Update `ProjectState::applyCommand(cmd::TogglePlay)` and `cmd::TogglePause` so starting playback from stopped (`!isPlaying_`) automatically switches to `TransportMode::Song` when `focusedPane_ == FocusedPane::Playlist`, switches to `TransportMode::Pattern` when `focusedPane_ == FocusedPane::ChannelRack || focusedPane_ == FocusedPane::PianoRoll`, and preserves current mode for `Mixer` and `Browser` (pushing `SetTransportMode` with `preservePlayhead = true` before `SetTransportPlaying`); verify via `ProjectState` unit tests across all 5 panes plus explicit `Ctrl-t` / `:mode` retention.
- [x] 2.3 Add an end-to-end headless engine/state regression test verifying that slicing an Audio clip with `S` while stopped in `PAT` mode at `sliceTick > 0` and then pressing `Space` or `Ctrl+Space` from the Playlist starts `SONG` playback at exact `sliceTick` (non-zero rendered audio matching the right half, not tick `0`).

## 3. Zoom-Accurate Playlist Waveform & Automation Rendering + Slice Alignment

- [x] 3.1 Extract a pure header-testable `PlaylistClipRenderGeometry` helper computing unclipped `(fullX, fullW)` and visible `(visibleX, visibleW)` clip coordinates, and update `PlaylistPane::paint()` to clip with `g.saveState()` / `g.reduceClipRegion(...)` while rendering Audio 64-bin `waveformPeaks` (skipping out-of-view bins) and Automation `AutomationClipGeometry` curves/handles in `(fullX, fullW)` space; verify via pure unit tests across zoom levels and an offscreen `PlaylistPane` `juce::Image` paint smoke test (zero real X11 windows).
- [x] 3.2 Add unit tests for `PlaylistModel::sliceClipAt()` across zoom levels, BPMs, and stretch ratios confirming exact `sourceOffsetSamples` and 64-bin windowed waveform peak alignment for both left and right halves after slicing.

## 4. `[AUDIO]` Channel Row Sample Override Propagation

- [x] 4.1 Update `ProjectState::pollSampleLoader()` so loading a new sample onto a `ChannelKind::AudioClip` row updates `ch.linkedAudioSamplePath`, updates `ch.name` from the file stem, updates every linked `PlaylistClip` (`samplePath`, `sample`, `label`, `sourceOffsetSamples = 0`, recomputed 64-bin `waveformPeaks`, updated `durationTicks` when `!durationManuallyEdited && !stretchEnabled`), and calls `rebuildAndPushPlaylistPlan()`; verify via unit and headless Song-render integration tests that the Playlist Audio clip plays the new one-shot sample.

## 5. Window-Aware `INSERT` Mode (`i`) on Playlist

- [x] 5.1 Update `ModalInputRouter::handleInsertStep()` to add an explicit `FocusedPane::Playlist` branch (`h`/`l` by `plSnap`, `j`/`k` by track, `Space`/`Enter` toggles/places active Pattern clip and advances right by `plSnap`, `x` deletes clip at cursor) and restrict Channel Rack step insertion strictly to `FocusedPane::ChannelRack`; verify via `ModalInputRouter` and `ProjectState` integration tests that Playlist `INSERT` mode edits Playlist clips without mutating Channel Rack steps, and `Mixer`/`Browser` emit no step mutations.

## 6. Smooth Movement Speed-Up (`f` `1x`/`4x`/`8x` + Momentary `Alt+h/j/k/l`)

- [x] 6.1 Add `bool alt = false;` to `KeyInput`, forward `key.getModifiers().isAltDown()` in `WorkspaceComponent::keyPressed()`, and implement `speedMultiplier_` (`1 -> 4 -> 8 -> 1` cycled via `f` in Normal, Visual, and `PlaylistGrab`) plus momentary `Alt+h/j/k/l` (`4x` while held without toggling) scaling Playlist/Piano Roll `h`/`l`, Mixer `j`/`k` (`0.5 / 2.0 / 4.0 dB`), and `PlaylistGrab` directional moves; verify via `ModalInputRouter` unit tests across all modes and panes.
- [x] 6.2 Update `StatuslineBar` (`updateViewState` + `paint` + `displayedSpeedMultiplier()`) to display `SPD 4x` / `SPD 8x` whenever `speedMultiplier_ > 1`; verify via offscreen `StatuslineBar` UI smoke test (zero real X11 windows).
- [x] 6.3 Document window-aware transport mode, Playlist `INSERT` mode, zoom-accurate slicing, `[AUDIO]` row override, and speed multiplier (`f` / `Alt+h/j/k/l`) in BOTH `docs/wiki/` (`Modes-and-Keybindings.md`, `Playlist-and-Arrangement.md`) and task-based docs (`docs/workflows/arrange-playlist.md`, `docs/index.md`, `docs/keywords.md`) plus `README.md` links; verify zero ASCII art (Mermaid only) and accurate keybindings.

## 7. Full-Suite & 4-Preset Sanitizer Verification

- [x] 7.1 Run the full automated unit, integration, headless engine, and offscreen UI test suites across all 4 CMake presets (`dev-debug`, `dev-asan-ubsan`, `dev-tsan`, `dev-release`) and verify zero test failures, zero sanitizer findings, and zero real X11 windows opened.
