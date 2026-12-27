# LeeOsDAW

**LeeOsDAW** is a fast, keyboard-first Digital Audio Workstation built in C++20 and JUCE 8. It combines an **FL Studio–style Channel Rack and flexible Mixer** with **Vim-style modal editing**, **always-live MIDI**, and **full mouse parity**—so you can program beats at typing speed or click and drag whenever you like.

> **Current Stage:** Phase 1 — *Playable Beat Core* (step sequencer, polyphonic sample playback, 16-insert DAG mixer with PDC, modal keyboard router, Ex command bar, and live MIDI/QWERTY jamming).

---

## Quick Start

### Build & Run

Make sure you have **CMake (>= 3.22)**, **Clang**, **Ninja**, and **Git** installed (JUCE 8 and Catch2 are downloaded automatically on the first configure).

```bash
cmake --preset default
cmake --build build -j
./build/leeos_daw_artefacts/RelWithDebInfo/LeeOsDAW
```

To run the test suite:

```bash
ctest --preset default
```

---

## Documentation Wiki

New to LeeOsDAW? Start at the **Wiki Home** or jump straight into the 60-second beat tutorial:

- **[Wiki Home](docs/wiki/Home.md)** — Core mental model, workspace layout diagram, and roadmap.
- **[Getting Started](docs/wiki/Getting-Started.md)** — Prerequisites, build presets, and *"Your First Beat in 60 Seconds"*.
- **[Modes & Keybindings](docs/wiki/Modes-and-Keybindings.md)** — Complete guide & cheat sheets for `NORMAL`, `INSERT`, `PLAY`, `VISUAL`, and `COMMAND` modes (including the 2-row QWERTY piano map).
- **[Ex Commands Reference](docs/wiki/Ex-Commands-Reference.md)** — Every `:` command (`:bpm`, `:steps`, `:add`, `:load`, `:route`, `:vol`, `:pan`, `:cutself`, `:q`) with copy-pasteable examples.
- **[Mixer & Signal Flow](docs/wiki/Mixer-and-Signal-Flow.md)** — Plain-English guide to Channel Rack -> Inserts -> Master routing, `Cut Self`, panning, solo propagation, cycle rejection, and automatic PDC.

---

## Coming Next (Roadmap)

LeeOsDAW is built in focused phases:
- **Phase 1 (Today):** Playable Beat Core — Channel Rack step sequencer, polyphonic sampler, 16-insert DAG mixer + PDC engine, modal Vim workflow, Ex commands, live QWERTY & MIDI input.
- **Phase 2 (Next):** CLAP/VST3 plugin hosting on mixer inserts, Piano Roll editor, and project save/load.
- **Phase 3 (Planned):** Playlist/Arrangement timeline and real-time audio time-stretching.
