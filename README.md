# LeeOsDAW

**LeeOsDAW** is a fast, keyboard-first Digital Audio Workstation built in C++20 and JUCE 8. It combines an **FL Studio–style Channel Rack, 960 PPQN Piano Roll, and flexible DAG Mixer** with **Vim-style modal editing**, **CLAP / VST3 / LV2 plugin hosting**, **always-live MIDI**, and **full mouse parity**—so you can program beats, melodies, and mixes at typing speed or click and drag whenever you like.

> **Current Stage:** Phase 2 — *Plugins, Piano Roll & Workflow* (CLAP/VST3/LV2 instruments & FX chains with crash-isolated out-of-process scanning, 960 PPQN Piano Roll with FL-style Slide notes, `/` Fuzzy Palette, docked Sample/Plugin Browser, Undo/Redo, and `.leeos` JSON project Save/Load).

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

## Documentation Wiki

New to LeeOsDAW? Start at the **Wiki Home** or jump straight into the 60-second beat & melody tutorial:

- **[Wiki Home](docs/wiki/Home.md)** — Core mental model, Phase 2 docked workspace layout, and roadmap.
- **[Getting Started](docs/wiki/Getting-Started.md)** — Prerequisites, build presets, and *"Your First Beat & Melody in 60 Seconds"*.
- **[Modes & Keybindings](docs/wiki/Modes-and-Keybindings.md)** — Complete guide & cheat sheets for all 6 modes (`NORMAL`, `INSERT`, `PLAY`, `VISUAL`, `COMMAND`, `PALETTE`), `Ctrl-w` / `g` navigation, and the 2-row QWERTY piano map.
- **[Piano Roll](docs/wiki/Piano-Roll.md)** — 960 PPQN melodic editing, Vim operators, transpose & quantize, and FL-style Slide portamento notes.
- **[Plugins & Workflow](docs/wiki/Plugins-and-Workflow.md)** — Crash-isolated `:scan`, loading CLAP/VST3/LV2 instruments & FX, headless `:param`, `/` Fuzzy Palette, Browser, Undo/Redo, and `.leeos` Save/Load.
- **[Ex Commands Reference](docs/wiki/Ex-Commands-Reference.md)** — Every `:` command (`:bpm`, `:steps`, `:add`, `:load`, `:route`, `:vol`, `:pan`, `:cutself`, `:w`, `:e`, `:scan`, `:plugin`, `:fx`, `:bypass`, `:rmfx`, `:param`, `:pr`, `:browser`, `:q`) with copy-pasteable examples.
- **[Mixer & Signal Flow](docs/wiki/Mixer-and-Signal-Flow.md)** — Plain-English guide to Channel Rack -> Insert FX Chains -> Master routing, `Cut Self`, panning, solo propagation, cycle rejection, and automatic PDC.

---

## Roadmap

LeeOsDAW is built in focused phases:
- **Phase 1 (Complete):** Playable Beat Core — Channel Rack step sequencer, polyphonic sampler, 16-insert DAG mixer + PDC engine, modal Vim workflow, Ex commands, live QWERTY & MIDI input.
- **Phase 2 (Today):** Plugins, Piano Roll & Workflow — Native CLAP + VST3/LV2 hosting (instruments & 8-slot insert FX chains), crash-isolated `leeos_plugin_scanner`, 960 PPQN Piano Roll with FL-style Slide notes, `/` Fuzzy Palette, docked Browser, Undo/Redo (`u` / `Ctrl-r`), and `.leeos` JSON Save/Load (`:w` / `:e`).
- **Phase 3 (Planned):** Playlist/Arrangement timeline, live audio recording, real-time audio time-stretching, and offline WAV bounce.
