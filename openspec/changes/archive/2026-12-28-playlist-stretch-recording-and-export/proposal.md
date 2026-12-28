# Proposal

## Why

Phase 1 delivered our lock-free real-time audio engine, 16-step Channel Rack, Mixer DAG with longest-path PDC, and modal Vim shell. Phase 2 added CLAP/VST3/LV2 plugin hosting, a crash-isolated scanner, a 960 PPQN Piano Roll with FL-style Slide notes, Undo/Redo, JSON project save/load, `/` fuzzy search, and a docked Browser.

Right now, however, LeeOsDAW is still a single-pattern loop instrument: users cannot arrange multiple patterns into a full song, drop and tempo-stretch audio loops in real time, route parallel reverb/delay sends or sidechain triggers, record live microphones/instruments to disk, or bounce a finished track to WAV. Phase 3 ("Arrange, Stretch, Record & Export") completes the end-to-end production workflow while preserving our zero-allocation RADSan audio callback and headless 5-tier verification standards.

## What Changes

- **Multi-Pattern Bank & Decoupled Playlist Arrangement**: Support multiple named patterns (`Pattern 1..N`) and a 960 PPQN Song-mode Playlist timeline holding three clip types on any track—**Pattern Clips**, **Audio Clips** (in-RAM decoded audio with trim/offset/gain/stretch), and **Automation Clips** (piecewise-linear breakpoint envelopes targeting mixer faders, pan, or plugin parameters)—with seamless **Pattern vs. Song** transport switching.
- **Real-Time `Stretch` Mode (0 ms RAM Read-Ahead)**: Add a pre-allocated real-time STFT phase-vocoder time-stretch / pitch-shift engine for Playlist audio clips that reads ahead in RAM to achieve 0 ms clip playback latency, maintaining pitch during live tempo changes and supporting creative pitch/time stretching with zero real-time heap allocations.
- **Parallel Mixer Sends & Sidechain Routing**: Extend `MixerDag` and `CompiledAudioPlan` from single-destination insert routing to weighted **parallel pre-fader and post-fader sends** (`insU -> insV` with independent send gain and pre/post tap) plus auxiliary **sidechain bus feeds** into FX `IPluginNode` slots, all automatically delay-compensated by longest-path PDC.
- **Live Armed Audio Input Recording**: Add lock-free audio input capture on armed mixer inserts via a pre-allocated SPSC ring buffer drained by a dedicated background WAV disk-writer thread, automatically importing the recorded take as a non-destructive Playlist audio clip when recording stops.
- **Offline WAV Bounce (32-bit Float & 16-bit PCM with TPDF Dither)**: Add a deterministic offline render engine (`:export <path> [32f|16b]`) that steps `AudioEngine` faster than real time over the Song or Pattern range, writing either 32-bit IEEE float WAV or 16-bit PCM WAV with triangular probability density function (TPDF) dithering.
- **Docked Playlist UI, Phase 3 Vim Grammar & Wiki Docs**: Add `PlaylistPane` (`ga` / `:playlist`), Pattern/Song mode indicator in `TransportBar`, Playlist Vim/mouse parity, Phase 3 Ex-commands (`:pat`, `:mode`, `:clip`, `:auto`, `:send`, `:sidechain`, `:stretch`, `:arm`, `:rec`, `:export`), and updated Mermaid-diagram wiki documentation.

## Capabilities

### New Capabilities
- `playlist-arrangement`: Multi-pattern bank, Pattern vs. Song transport mode, and 960 PPQN Playlist timeline hosting Pattern clips, Audio clips, and breakpoint Automation clips with modal Vim and mouse editing.
- `realtime-stretch`: Pre-allocated real-time STFT phase-vocoder time-stretching and pitch-shifting for in-RAM Playlist audio clips with 0 ms clip latency and live tempo tracking.
- `live-recording-and-export`: Lock-free armed audio input recording via SPSC ring buffer to background WAV disk writer, plus deterministic offline WAV export in 32-bit float and 16-bit TPDF-dithered PCM formats.

### Modified Capabilities
- `mixer-dag`: Adds weighted parallel pre-fader/post-fader sends and auxiliary sidechain bus routing into insert FX plugins with automatic longest-path PDC across all parallel send paths.
- `vim-workspace`: Adds the docked Playlist pane (`ga`), Pattern/Song mode toggle, Playlist Vim motions/operators, and Phase 3 Ex-commands (`:pat`, `:mode`, `:clip`, `:auto`, `:send`, `:sidechain`, `:stretch`, `:arm`, `:rec`, `:export`).
- `project-persistence`: Extends versioned `.leeos` JSON persistence (`schemaVersion: 2`, backward-compatible with `v1` files) and `UndoStack` snapshots to include multi-pattern banks, Playlist tracks/clips, Stretch parameters, and Mixer parallel sends.

## Impact

- **Core Engine (`src/engine/`)**: New `StftStretcher`, `PlaylistSchedule`, `AudioRecorder`, and `OfflineExporter`; extended `AudioEngine`, `DeviceController` (audio input capture), `MixerDag` (parallel pre/post sends & sidechain buffers), and `PluginNode` (optional sidechain stereo input pointers).
- **Model & Serialization (`src/model/`)**: New `Playlist.h/.cpp` (multi-pattern bank + clips + automation); extended `ProjectState`, `UndoStack`, `ProjectSerializer` (`v2` + `v1` migration), `ProjectCommand`, `CommandParser`, and `ModalInputRouter`.
- **UI & Docs (`src/ui/`, `docs/wiki/`, `README.md`)**: New `PlaylistPane.h/.cpp`; updated `TransportBar`, `MixerPane`, `StatuslineBar`, `WorkspaceComponent`, `README.md`, and `docs/wiki/` (Mermaid diagrams only).
- **Testing (`tests/`)**: Dedicated unit/integration tests for Playlist/Automation, STFT Stretch, Parallel Sends/Sidechain PDC, Recording Ring Buffer, and Offline 32f/16b-TPDF Export, plus a Phase 3 2-minute soak test and Phase 3 golden null-test verified across `default`, `radsan`, `asan-ubsan`, and `tsan` (keeping Phase 1 & Phase 2 golden fixtures green).
