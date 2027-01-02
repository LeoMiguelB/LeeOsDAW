# LeeOsDAW

**LeeOsDAW** is a fast, keyboard-first Digital Audio Workstation built in C++20 and JUCE 8. It combines an **FL Studio–style Channel Rack, 960 PPQN Piano Roll, Multi-Pattern Song Playlist, and flexible DAG Mixer** with **Vim-style modal editing**, **CLAP / VST3 / LV2 plugin hosting**, **real-time STFT time-stretching**, **parallel sends & sidechain**, **live audio recording**, **offline WAV export**, and **full mouse parity**—so you can program beats, melodies, full arrangements, and mixes at typing speed or click and drag whenever you like.

> **Current Stage:** Phase 3 — *Playlist, Stretch, Recording & Export* (64-pattern bank, 16-track Song Playlist with Pattern/Audio/Automation clips, 0 ms RAM-read-ahead STFT time-stretch & pitch-shift, pre/post parallel Mixer sends & zero-bleed sidechain with full PDC, lock-free armed audio recording, 32-bit float & 16-bit TPDF-dithered offline WAV bounce, and `.leeos` v2 JSON save/load with v1 migration).

---

## Quick Start

### Build & Run

Make sure you have **CMake (>= 3.22)**, **Clang**, **Ninja**, and **Git** installed (JUCE 8, CLAP 1.2.2, and Catch2 are downloaded automatically on the first configure).

```bash
cmake --preset default
cmake --build build -j
./build/leeos_daw_artefacts/RelWithDebInfo/LeeOsDAW
```

To run the full test suite:

```bash
ctest --preset default
```

---

## Documentation

Looking for **how to do a task** or searching by keyword? Start with the workflow guides:

Sample Picker preserves UTF-8 characters in filenames and UI text.

- **[Docs Home](docs/index.md)** — Task-based navigation ("I want to...") and map of all workflow guides.
- **[Keyword Index](docs/keywords.md)** — Remember one keyword (e.g., `sidechain`, `pause`, `slide`, `prolong`, `rename`, `stretch`) and jump straight to the right page.

### Deep Reference Wiki

- **[Wiki Home](docs/wiki/Home.md)** — Core mental model, Phase 3 docked workspace layout, and roadmap.
- **[Getting Started](docs/wiki/Getting-Started.md)** — Prerequisites, build presets, and *"Your First Beat, Arrangement & WAV Bounce in 60 Seconds"*.
- **[Modes & Keybindings](docs/wiki/Modes-and-Keybindings.md)** — Complete guide & cheat sheets for all 7 modes (`NORMAL`, `INSERT`, `PLAY`, `VISUAL`, `COMMAND`, `PALETTE`, `PICKER`), formatted and wrapping in-DAW Markdown help (`F1`/`?`/`:help`), plugin-aligned QWERTY piano (`Ctrl-t`, 9 scale lock presets, octave/velocity, live MIDI recording `Ctrl-r`, live Piano Roll key highlight, audible monitoring but no take capture during count-in), returning PLAY input from an open plugin editor, `PLAY`-mode 2D pointer expression (`Ctrl-e` / `Ctrl-l`, `SPRING`/`LATCH`, `Esc` release), arrow keys, `gg`/`G`, `g<Space>` seek-and-play, `showcmd` statusline prefixes, center-stack `Ctrl-w j`/`k`, clipboard paste (`Ctrl-v`/`Ctrl-u`/`Ctrl-w`), and Neovim-style floating Sample Picker (`gf`).
- **[Piano Roll](docs/wiki/Piano-Roll.md)** — 960 PPQN melodic editing, timed note audition, live keyboard strip highlight, mouse drag-to-move/right-edge-resize/right-click-delete, scroll/zoom, ruler seek, overlap `x` delete, stay-in-`VISUAL` transpose & velocity nudge, `]c`/`[c` channel switch, and FL-style Slide portamento notes.
- **[Playlist & Stretch](docs/wiki/Playlist-and-Stretch.md)** — Multi-pattern bank (`:pat`), Song vs. Pattern mode (`:mode`), 16×256 scrollable/zoomable viewport, clickable bar/beat ruler seek, overlap `x` delete, active-pattern-length stamping, truthful Cut indicator (`Cut @ Bar B.b (S)`), multi-loop Audio playback, windowed Audio slicing, OS/Browser drag-and-drop & context-aware `gf` Audio clips, mouse clip drag-to-move, FL-style Stretch Toggle (`T`, `{`/`}`, right-edge drag, `:fit <bars>`), natural-duration return to exact `1.0x` while preserving clip pitch offset, and real-time 0 ms STFT time-stretching & pitch-shifting (`:stretch`).
- **[Plugins & Workflow](docs/wiki/Plugins-and-Workflow.md)** — Crash-isolated `:scan`, V2 out-of-process live plugin sandboxing (`:sandbox`, `:reload`, `gr`) with buffer-scaled RT deadlines (`2..18 ms`), native CLAP/VST3/LV2 Attached/Detached GUIs (`go`, `:editor <attach|detach|toggle>`, `Ctrl-Shift-d`, `Ctrl-Esc`), headless `:param`, `/` Fuzzy Palette, Browser, Undo/Redo, `.leeos` Save/Load, and diagnostics/crash logs.
- **[Recording & Export](docs/wiki/Recording-and-Export.md)** — Arming mixer inserts (`:arm`), lock-free live recording (`:rec`) with automatic Playlist take import, and offline 32-bit float / 16-bit TPDF-dithered WAV bounce (`:export`).
- **[Ex Commands Reference](docs/wiki/Ex-Commands-Reference.md)** — Every `:` command (`:bpm`, `:steps`, `:add`, `:rename`, `:load`, `:load!`, `:pick`, `:roots`, `:route`, `:send`, `:sidechain`, `:vol`, `:pan`, `:cutself`, `:fill`, `:clearpr`, `:pitch`, `:pat`, `:patclone`, `:patdel`, `:patrename`, `:mode`, `:playlist`, `:clip`, `:auto`, `:stretch`, `:fit`, `:snap`, `:stepview`, `:qwerty`, `:midirec`, `:arm`, `:rec`, `:export`, `:w`, `:e`, `:autosave`, `:scan`, `:plugin`, `:fx`, `:bypass`, `:rmfx`, `:param`, `:sandbox`, `:editor`, `:reload`, `:pr`, `:browser`, `:q`, `:q!`, `:wq`) with copy-pasteable examples.
- **[Mixer & Signal Flow](docs/wiki/Mixer-and-Signal-Flow.md)** — Plain-English guide to Channel Rack -> 8-slot FX Inspector (`1`–`8`/`Ctrl-j`/`Ctrl-k`/`b`/`x`/`J`/`K`/`go`/`gr`) -> coalesced single-undo fader drags -> Pre/Post Parallel Sends -> Zero-Bleed Sidechain -> Master routing, `Cut Self`, panning, solo propagation, cycle rejection, and automatic multi-path PDC.

---

## Roadmap

LeeOsDAW is built in focused phases:
- **Phase 1 (Complete):** Playable Beat Core — Channel Rack step sequencer, polyphonic sampler, 16-insert DAG mixer + PDC engine, modal Vim workflow, Ex commands, live QWERTY & MIDI input.
- **Phase 2 (Complete):** Plugins, Piano Roll & Workflow — Native CLAP + VST3/LV2 hosting (instruments & 8-slot insert FX chains), crash-isolated `leeos_plugin_scanner`, 960 PPQN Piano Roll with FL-style Slide notes, `/` Fuzzy Palette, docked Browser, Undo/Redo (`u` / `Ctrl-r`), and `.leeos` JSON Save/Load (`:w` / `:e`).
- **Phase 3 (Today):** Playlist, Stretch, Recording & Export — 64-pattern bank, 16-track Song Playlist (Pattern, Audio, and Automation clips), real-time 0 ms RAM-read-ahead STFT `Stretch` (time-stretch + pitch-shift + BPM lock), parallel pre/post Mixer sends & zero-bleed sidechain with full PDC, lock-free armed audio recording with auto-import, and offline 32-bit float / 16-bit TPDF-dithered WAV export.

## Unified Directory Picker & Paths Manager

Manage plugin search paths, sample library roots, and default recording/export directories from the floating 3-tab Paths Manager (`:paths`, `:pluginpaths`, `/` Palette, or the Browser `Paths` button), backed by `~/.config/LeeOsDAW/paths.json` (with automatic migration from `browser_roots.json`). All folder-selection actions (`:roots add`, `:pluginpaths add`, `:scan!`, `:browser!`, and Paths Manager tabs) open the keyboard-first Neovim-style Unified Directory Picker with `Ctrl-o` native OS folder dialog fallback.

---

## License

LeeOsDAW is dual-licensed:

- **Open Source (GNU AGPLv3):** Free to use, study, modify, and distribute under the terms of the [GNU Affero General Public License v3.0](LICENSE). Musicians, producers, and studios are free to use LeeOsDAW to create and release commercial music.
- **Commercial License:** If you wish to incorporate, fork, or redistribute LeeOsDAW in a proprietary or closed-source product without the copyleft obligations of the AGPLv3, contact the repository maintainer to arrange a commercial license.

See [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) for attributions and licenses of third-party libraries (JUCE 8, CLAP, Signalsmith Stretch, Signalsmith Linear, and Catch2).
