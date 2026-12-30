# Design

## Context

This design addresses seven tightly related daily-driver friction points and bugs identified at `HEAD` (`5578ffc`) across `ModalInputRouter`, `ProjectState`, `AudioEngine`, `PlaylistPane`, `MixerPane`, `ChannelRackPane`, `FuzzyPaletteOverlay`, `StatuslineBar`, and `WorkspaceComponent`. See [proposal.md](proposal.md) for motivation and [specs/](specs/) for behavioral contracts.

All subsystems MUST preserve LeeOsDAW's core architectural invariants:
- **Zero heap allocations, locks, or disk I/O on the real-time audio thread.**
- **Pure C++20 testable seams** in `src/model/` and `src/engine/` with zero GUI display server or hardware audio/MIDI dependencies.
- **Offscreen JUCE UI smoke tests** rendering into `juce::Image` / simulated input hooks with zero real X11/Wayland windows.

## Goals / Non-Goals

**Goals:**
- Provide fast, discoverable mouse + keyboard FX and Instrument plugin pickers using the existing `FuzzyPaletteOverlay` infrastructure with format badges (`CLAP`/`VST3`/`LV2`).
- Make transport playback start (`Space`/`Ctrl+Space`) window-aware (`PAT` <-> `SONG`) while preserving the playhead tick set by `SlicePlaylistClip` (`S`).
- Fix zoomed-in Playlist waveform and automation curve compression by rendering in unclipped timeline coordinates with graphics clipping.
- Propagate `[AUDIO]` (`ChannelKind::AudioClip`) sample reloads to all linked Playlist clips and the compiled engine plan.
- Make `InsertStep` (`i`) strictly window-aware with native Playlist clip placement.
- Add smooth, reversible directional speed scaling (`f` `1x`/`4x`/`8x` + momentary `Alt+h/j/k/l`) with `StatuslineBar` feedback.

**Non-Goals:**
- Adding a separate standalone plugin browser window (reuses existing floating `FuzzyPaletteOverlay`).
- Changing explicit `Ctrl-t` or `:mode pat|song` semantics (explicit switches continue to reset the transport clock as before).
- Replacing the 64-bin `waveformPeaks` data representation on `PlaylistClip` (unclipped coordinate projection + accurate windowed peak recomputation on slice/reload solves zoom alignment without changing serialization schemas).

## Architecture Overview

```mermaid
flowchart LR
    subgraph UI["UI Layer (Offscreen-Testable JUCE)"]
        MP["MixerPane\nempty FX click / right-click"]
        CR["ChannelRackPane\nright-click Load Instrument"]
        PL["PlaylistPane\nunclipped fullX/fullW + clipRegion"]
        FP["FuzzyPaletteOverlay\nformat badges CLAP/VST3/LV2"]
        SB["StatuslineBar\nSPD 4x / 8x badge"]
        WC["WorkspaceComponent\nAlt fwd + filtered entries"]
    end

    subgraph Model["Pure C++20 Model (Headless Seams)"]
        MR["ModalInputRouter\nPlaylist Insert + speedMult + f/Alt + a/Enter"]
        PS["ProjectState\nwindow-aware TogglePlay/Pause\npollSampleLoader AudioClip sync"]
        PM["PlaylistModel\nsliceClipAt + windowed peaks"]
    end

    subgraph Engine["RT-Safe Audio Engine"]
        AE["AudioEngine\nSetTransportMode(preservePlayhead)"]
        TC["TransportClock\nseekToTick / totalTicks"]
    end

    MP --> WC
    CR --> WC
    WC --> MR
    WC --> FP
    MR --> PS
    PS --> PM
    PS --> AE
    AE --> TC
    PS --> PL
    MR --> SB
```

## Decisions

### 1. Pre-Filtered Fuzzy Palette for Effect & Instrument Plugins
- **Decision**: Introduce `enum class FuzzyPaletteFilter : uint8_t { All, EffectsOnly, InstrumentsOnly };` in `ProjectCommand.h`, carried by `cmd::OpenFuzzyPalette{FuzzyPaletteFilter filter = FuzzyPaletteFilter::All;}` and stored on `ProjectState::fuzzyPaletteFilter_`.
  - `WorkspaceComponent::rebuildFuzzyEntries()` filters entries according to `state_.fuzzyPaletteFilter()`:
    - `All`: existing actions + plugins + params (default `/` behavior).
    - `EffectsOnly`: only `!desc.isInstrument` plugins from `pluginCatalog_`.
    - `InstrumentsOnly`: only `desc.isInstrument` plugins from `pluginCatalog_`.
  - Plugin `FuzzyEntry::detail` includes the format badge from `pluginFormatName(desc.format)` (e.g. `"CLAP · Effect"` or `"VST3 · Instrument"`), rendered clearly in `FuzzyPaletteOverlay::paint`.
  - Confirming an `inst:` entry in `WorkspaceComponent::executeFuzzyEntry()` checks `state_.channelCount() == 0`: if empty, it first dispatches `cmd::AddChannel{}` (or loads onto index 0 after adding) before `cmd::LoadInstrumentPlugin{targetCh, id}`.
  - Entry points:
    - `MixerPane::simulateFxSlotClick(int slot)`: if `!strips_[selectedStrip_].fxSlots[clampedSlot].occupied`, dispatches `cmd::OpenFuzzyPalette{FuzzyPaletteFilter::EffectsOnly}` instead of `cmd::OpenPluginEditor`.
    - `MixerPane::mouseDown` right-click FX slot menu: adds item `"Add FX Plugin..."` dispatching `cmd::OpenFuzzyPalette{FuzzyPaletteFilter::EffectsOnly}`.
    - `ChannelRackPane::showChannelMenu`: adds item `"Load Instrument Plugin..."` dispatching `cmd::OpenFuzzyPalette{FuzzyPaletteFilter::InstrumentsOnly}`.
    - `ModalInputRouter::handleNormal`: in `FocusedPane::Mixer`, `a` dispatches `OpenFuzzyPalette{EffectsOnly}`, and `Enter` checks `ctx.isMixerFxSlotOccupied(cursor_.mixerStrip, cursor_.fxSlot)` — if empty, opens `OpenFuzzyPalette{EffectsOnly}`, otherwise dispatches `OpenPluginEditor`. In `FocusedPane::ChannelRack`, `a` dispatches `OpenFuzzyPalette{InstrumentsOnly}`.
- **Alternative Considered**: Creating a dedicated modal `PluginPickerDialog` component. Rejected because `FuzzyPaletteOverlay` already has multi-token fuzzy scoring, keyboard navigation (`Ctrl-n`/`Ctrl-p`/`Up`/`Down`/`Enter`/`Esc`), and full offscreen UI test hooks (`simulateRowClick`, `activateSelected`).

### 2. Window-Aware Transport Mode & Playhead Preservation After `S` Slice
- **Decision**:
  - In `ProjectState::applyCommand(cmd::TogglePlay)` and `cmd::TogglePause`: when transitioning `!isPlaying_ -> true`, inspect `focusedPane_`:
    - `FocusedPane::Playlist` -> desired mode `TransportMode::Song`.
    - `FocusedPane::ChannelRack` or `FocusedPane::PianoRoll` -> desired mode `TransportMode::Pattern`.
    - `FocusedPane::Mixer` or `FocusedPane::Browser` -> keep `transportMode_` unchanged.
  - If `desiredMode != transportMode_`, update `transportMode_ = desiredMode` and push `AudioCommand{AudioCommandType::SetTransportMode, intValue = (desiredMode == Song ? 1 : 0), boolValue1 = true /* preservePlayhead */}` **before** pushing `SetTransportPlaying(playing=true, rewind=false)`.
  - In `AudioEngine::processCommandQueue()` for `AudioCommandType::SetTransportMode`:
    - Only call `clock_.reset()` when `!cmd.boolValue1`.
    - Always call `voicePool_.allNotesOff()` and reset per-clip `wasPlaying`/`lastLoopIdx` flags on `activePlaylistPlan_` so audio clips re-prime cleanly from `clock_.totalTicks()`.
  - Explicit `cmd::SetTransportMode` (`Ctrl-t`, `:mode pat|song`) leaves `boolValue1 = false` so manual mode switches retain their existing reset-to-0 behavior.
- **Why**: Previously `SetTransportMode` unconditionally called `clock_.reset()`, which would wipe out `sliceTick` set by `cmd::SlicePlaylistClip` whenever auto-switching from `PAT` to `SONG`. Passing `boolValue1 = true` is a zero-allocation, lock-free RT-safe fix.

### 3. Unclipped Zoom-Accurate Playlist Waveform & Automation Rendering
- **Decision**:
  - Extract a pure, header-testable geometry helper `PlaylistClipRenderGeometry` (in `src/ui/PlaylistPane.h` or `src/model/Playlist.h`) computing:
    - `visibleX`, `visibleW` from `[drawStart, drawEnd]`
    - `fullX = gridX + (c.startTick - baseTick) * pxPerTick`
    - `fullW = std::max(8.0f, c.durationTicks * pxPerTick - 2.0f)`
  - In `PlaylistPane::paint`:
    - Draw the rounded clip background at `(visibleX, y, visibleW, h)`.
    - Wrap both the 64-bin Audio waveform peak loop and the Automation `AutomationClipGeometry` polyline/handle drawing inside `g.saveState(); g.reduceClipRegion(juce::Rectangle<float>(visibleX, y, visibleW, h).toNearestInt()); ... g.restoreState();`.
    - Compute waveform bin positions `bx = fullX + b * (fullW / bins)` (skipping bins completely outside `[visibleX, visibleX + visibleW]` for O(visible) draw performance) and construct `AutomationClipGeometry{fullX, y, fullW, h, 4.0f, std::max<int64_t>(1, c.durationTicks)}`.
  - Keep `PlaylistModel::sliceClipAt` verified across zoom levels and BPM/stretch ratios for exact `sourceOffsetSamples` and 64-bin `computeWindowedWaveformPeaks`.

### 4. `[AUDIO]` Channel Sample Reload Propagation
- **Decision**:
  - In `ProjectState::pollSampleLoader()`: after updating `sampleCacheByPath_`, `liveSamples_`, `ch.samplePath`, `ch.activeSample`, and pushing `AudioCommandType::SetChannelSample`:
    - If `ch.kind == ChannelKind::AudioClip`:
      - Capture `const std::string oldPath = ch.linkedAudioSamplePath;`
      - Update `ch.linkedAudioSamplePath = res.path;`
      - Update `ch.name = std::filesystem::path(res.path).stem().string();` (fallback `"Audio"` if empty).
      - Compute `const auto newPeaks = computeWaveformPeaks(*rawPtr);` and natural `newDurationTicks` from `rawPtr->numFrames`, `rawPtr->sampleRate`, and `bpm_`.
      - Iterate `playlist_.clips()`: for every `PlaylistClip` with `kind == PlaylistClipKind::Audio && ((!oldPath.empty() && samplePath == oldPath) || id == ch.linkedAudioClipId)`:
        - Set `clip.samplePath = res.path`, `clip.sample = rawPtr`, `clip.label = ch.name`, `clip.sourceOffsetSamples = 0`, `clip.waveformPeaks = newPeaks`, `clip.hasWaveformPeaks = true`, `clip.pendingDecode = false`.
        - If `!clip.durationManuallyEdited && !clip.stretchEnabled`, update `clip.durationTicks = newDurationTicks`.
      - Call `rebuildAndPushPlaylistPlan()`.
- **RT-Safety**: All peak computation and `CompiledPlaylistPlan` allocation occur on the UI thread; the audio thread receives the new plan atomically via `SwapPlaylistPlan` and retires the old one to `trashQueue_`.

### 5. Window-Aware `INSERT` Mode (`i`) on Playlist
- **Decision**:
  - In `ModalInputRouter::handleInsertStep(const KeyInput& key, const GridContext& ctx)`:
    - Keep `FocusedPane::PianoRoll` branch unchanged.
    - Add explicit `if (focusedPane_ == FocusedPane::Playlist)` branch:
      - `h`/`l`: move `cursor_.playlistTick` by `±plSnap` (`std::max<int64_t>(kNoneSnapMicroStepTicks, ctx.playlistSnapTicks)`), clamp, emit `MoveCursor`.
      - `j`/`k`: move `cursor_.playlistTrack` by `±1`, clamp, emit `MoveCursor`.
      - `Space`/`Enter`: emit `cmd::TogglePlaylistClip{cursor_.playlistTrack, cursor_.playlistTick, 0, -1}`, advance `cursor_.playlistTick += plSnap`, clamp, emit `MoveCursor`.
      - `x`: emit `cmd::DeleteClipAtCursor{cursor_.playlistTrack, cursor_.playlistTick}`.
    - Wrap existing Channel Rack `h`/`l`/`j`/`k`/`Space`/`Enter`/`x` step insertion strictly inside `if (focusedPane_ == FocusedPane::ChannelRack)`.
    - Other panes (`Mixer`, `Browser`) ignore step/clip insertion keys in `InsertStep` mode.

### 6. Smooth Movement Speed-Up (`f` `1x`/`4x`/`8x` + Momentary `Alt+h/j/k/l`)
- **Decision**:
  - Add `bool alt = false;` to `KeyInput` in `ProjectCommand.h` and populate `input.alt = key.getModifiers().isAltDown();` in `WorkspaceComponent::keyPressed`.
  - Add `int speedMultiplier_ = 1;` (`1`, `4`, or `8`) with `int speedMultiplier() const noexcept` and `int effectiveSpeedMultiplier(const KeyInput& key) const noexcept` on `ModalInputRouter`:
    - `effectiveSpeedMultiplier(key)`: if `key.alt`, returns `std::max(4, speedMultiplier_)` (so `Alt` gives momentary `4x` from `1x`, and at least `4x` if already sped up, without mutating `speedMultiplier_`).
    - Pressing unmodified `f` (no `ctrl`, no `shift`, no `g`/`z` prefix) in `Normal`, `Visual`, or `PlaylistGrab` cycles `speedMultiplier_`: `1 -> 4 -> 8 -> 1`.
    - Verified conflict-free: `f` is currently unbound in Normal, Visual, and `PlaylistGrab` (only `zf`, `gf`, and `Shift+F` are bound).
  - Apply `const int spd = effectiveSpeedMultiplier(key);` to smooth directional motions:
    - Playlist `h`/`l` in Normal, Visual, and `PlaylistGrab`: `delta = dir * count * spd * plSnap`.
    - Piano Roll `h`/`l` in Normal and Visual: `delta = dir * count * spd * snap`.
    - Mixer `j`/`k` in Normal: `delta = (key.ch == 'k' ? 0.5f : -0.5f) * static_cast<float>(count * spd)` (`0.5 dB` -> `2.0 dB` -> `4.0 dB`).
    - `PlaylistGrab` `j`/`k` track moves and `h`/`l` move/resize/stretch deltas scale by `spd`.
  - Display in `StatuslineBar`: cache `speedMultiplier_` in `updateViewState` and render a highlighted `SPD 4x` or `SPD 8x` pill when `speedMultiplier_ > 1`, plus getter `displayedSpeedMultiplier()` for offscreen UI tests.

## Unit-Test Seams & Headless Verification Strategy

| Subsystem | Pure C++20 Unit / Integration Seam | Headless System / Offscreen UI Seam |
| --- | --- | --- |
| Plugin Picker | `ModalInputRouter::handleKey` (`a`, `Enter` on empty/occupied FX slot via `GridContext::isMixerFxSlotOccupied`), `FuzzyPaletteModel` filtering & format badges | `MixerPane::simulateFxSlotClick`, `WorkspaceComponent::rebuildFuzzyEntries` & `activateFuzzyPaletteSelection` offscreen tests |
| Window-Aware Transport & Post-Slice Play | `ProjectState::applyCommand` (`FocusPane`, `SlicePlaylistClip`, `TogglePlay`, `TogglePause`) + `HeadlessAudioHarness` stepping `AudioEngine::processBlock` | Verify rendered output buffer matches right-half audio samples starting at exact `sliceTick` (non-zero RMS at `sliceTick`, not tick `0`) |
| Zoom-Accurate Waveform & Automation | Pure `PlaylistClipRenderGeometry` math tests across zoom levels & scroll offsets; `PlaylistModel::sliceClipAt` sample-offset & 64-bin peak tests | `PlaylistPane::paint` offscreen `juce::Image` smoke test at high zoom with zero X11 windows |
| `[AUDIO]` Row Override | `ProjectState::pollSampleLoader` with synthetic `SampleData` buffers verifying `PlaylistClip` fields + `rebuildAndPushPlaylistPlan()` | Headless `AudioEngine::processBlock` rendering Song mode confirming new sample audio plays on the Playlist |
| Playlist `INSERT` Mode | `ModalInputRouter::handleKey` (`i`, `Space`, `Enter`, `h/j/k/l`, `x`) across `Playlist`, `ChannelRack`, `Mixer`, `Browser` | `ProjectState` integration test confirming clips placed on Playlist with zero Channel Rack step mutations |
| Speed Multiplier (`f` / `Alt`) | `ModalInputRouter::handleKey` (`f` cycling, `Alt+h/j/k/l` momentary 4x, Normal/Visual/PlaylistGrab scaling) | `StatuslineBar::updateViewState` + offscreen `paint` verifying `SPD 4x`/`SPD 8x` display |

### Sanitizer & Preset Verification Matrix
All changes MUST pass across all 4 CMake presets before completion:
1. `dev-debug` (assertions & debug checks)
2. `dev-asan-ubsan` (AddressSanitizer + UndefinedBehaviorSanitizer)
3. `dev-tsan` (ThreadSanitizer on RT audio / command queue / sample loader)
4. `dev-release` (optimized release build)

## Risks / Trade-offs

- **Alt key interception by Linux window managers** → Mitigation: `f` provides a WM-independent toggleable `1x`/`4x`/`8x` workflow in addition to momentary `Alt+h/j/k/l`.
- **Clipping region overhead in `PlaylistPane::paint`** → Mitigation: Skip waveform bins whose `[bx, bx + binW]` falls outside `[visibleX, visibleX + visibleW]` so zoomed-in rendering does O(visible bins) draw calls.
- **`SetTransportMode` playhead preservation vs. manual mode toggle** → Mitigation: Only set `preservePlayhead = true` on automatic start-from-stopped switches; explicit `Ctrl-t` / `:mode` keeps `preservePlayhead = false` so existing tests and user expectations remain intact.
