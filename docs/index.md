---
title: LeeOsDAW Documentation
description: Workflow-first guides, searchable keyword index, and full reference for LeeOsDAW.
keywords: [home, docs, overview, workflows, controls, guide, start]
---

# LeeOsDAW Documentation

LeeOsDAW is a keyboard-first, mouse-friendly Digital Audio Workstation. Use the **Workflow Guides** below to learn controls by what you want to do, or jump straight to a term in the **[Keyword Index](keywords.md)**.

> **Lost in the app?** Press `Esc` from any mode to return to `NORMAL` mode and stop stuck notes. Press `/` to fuzzy-search actions, plugins, parameters, and samples.

---

## I Want To...

| Goal | Go To | Jump Keywords |
| :--- | :--- | :--- |
| Build a drum beat from samples | [Make a Beat](workflows/make-a-beat.md) | `kick`, `snare`, `step`, `insert`, `cutself`, `load`, `picker`, `audition`, `fill`, `pitch` |
| Write chords, melodies, or 808 glides | [Write Melodies & Slides](workflows/write-melodies-and-slides.md) | `piano roll`, `ghost`, `velocity lane`, `slide`, `chord`, `transpose`, `quantize`, `velocity`, `audition`, `ruler`, `drag`, `clearpr`, `unified steps` |
| Turn patterns into a full track | [Arrange a Song](workflows/arrange-a-song.md) | `playlist`, `cliproute`, `clipgain`, `scroll`, `zoom`, `seek`, `ruler`, `g<Space>`, `pattern`, `patclone`, `patdel`, `patrename`, `song`, `clip`, `drag and drop`, `move clip`, `waveform`, `gf`, `slice`, `automation`, `breakpoints`, `fade` |
| Fit a loop to your project tempo | [Time-Stretch & Pitch-Shift](workflows/time-stretch-and-pitch.md) | `stretch`, `fit`, `T`, `{`, `}`, `natural duration`, `1x`, `bpm lock`, `pitch`, `half-time`, `stft` |
| Balance levels, sends & sidechain | [Mix, Route & Sidechain](workflows/mix-and-route.md) | `fader`, `pan drag`, `reset`, `rmsend`, `badges`, `fx inspector`, `reorder`, `undo coalesce`, `pan`, `bus`, `send`, `pre`, `post`, `sidechain`, `pdc` |
| Add synths, FX & recover crashes | [Use & Recover Plugins](workflows/use-plugins.md) | `scan`, `vst3`, `clap`, `lv2`, `fx`, `param`, `editor`, `attach`, `detach`, `sandbox`, `reload` |
| Record a mic/line take or bounce WAV | [Record & Export](workflows/record-and-export.md) | `arm`, `rec`, `record`, `export`, `export!`, `bounce`, `32f`, `16b`, `dither` |
| Move fast, resize panes & save | [Navigate & Manage Workspace](workflows/navigate-and-customize.md) | `ctrl-w`, `arrows`, `speed`, `SPD`, `f`, `gg`, `G`, `history`, `showcmd`, `resize`, `palette`, `browser`, `picker`, `paste`, `roots`, `rename`, `undo`, `save`, `autosave`, `recover`, `w!`, `e!`, `pause` |

---

## Documentation Map

### Start Here
- **[Getting Started (60-Second Walkthrough)](wiki/Getting-Started.md)** — Prerequisites, build, and your first beat-to-WAV session.
- **[Keyword Index](keywords.md)** — Remember one word, find the exact page and control in seconds.

### Workflow Guides
Short, task-focused pages that explain controls in terms of what you're doing:
1. [Make a Beat](workflows/make-a-beat.md) — Pick and audition samples (`gf`), step-sequence, duplicate bars, choke 808s.
2. [Write Melodies & Slides](workflows/write-melodies-and-slides.md) — 960 PPQN Piano Roll, snap, chords, FL-style Slide, transpose, quantize.
3. [Arrange a Song](workflows/arrange-a-song.md) — 64-pattern bank, Playlist clips, slicing, muting, automation ramps.
4. [Time-Stretch & Pitch-Shift](workflows/time-stretch-and-pitch.md) — 0 ms STFT stretching, pitch shifting, BPM-locking audio clips.
5. [Mix, Route & Sidechain](workflows/mix-and-route.md) — Faders, panning, submix buses, parallel sends, zero-bleed sidechain.
6. [Use & Recover Plugins](workflows/use-plugins.md) — Isolated scanning, loading instruments & FX, headless params, sandboxing, reload.
7. [Record & Export](workflows/record-and-export.md) — Armed live recording with Playlist auto-import, 32-bit float / 16-bit TPDF WAV bounce.
8. [Navigate & Manage Workspace](workflows/navigate-and-customize.md) — Modes, transport (`Space` / `Ctrl+Space`), pane resizing, search, Sample Picker with Unicode filename display, clipboard paste, library roots, undo, save/load, plugin-aligned QWERTY Piano (`Ctrl-t`), restoring PLAY input from a plugin editor, scale lock, live MIDI recording (`Ctrl-r`), live monitoring versus take recording during count-in, and 2D pointer expression (`Ctrl-e` / `Ctrl-l`).

### Complete Reference
Deep lookup tables when you want every key or parameter:
- [Ex Commands Reference](wiki/Ex-Commands-Reference.md) — All `:` commands, syntax, ranges, and examples.
- [Modes & Keybindings](wiki/Modes-and-Keybindings.md) — Full 8-mode cheat sheet (incl. `PICKER` and the formatted, wrapping `HELP` overlay on `F1`/`?`/`:help`), `Ctrl-w`, `g`-prefix, counts, plugin-aligned QWERTY piano (`Ctrl-t`, scale lock, octave/velocity, live MIDI record `Ctrl-r`), restoring PLAY input after returning from a plugin editor, and `PLAY`-mode 2D pointer expression (`Ctrl-e` / `Ctrl-l`).
- [Mixer & Signal Flow](wiki/Mixer-and-Signal-Flow.md) — Plain-English audio routing, DAG cycle rejection, and multi-path PDC.
- [Piano Roll Reference](wiki/Piano-Roll.md) — Deep dive on 960 PPQN timing and Slide mechanics.
- [Playlist & Stretch Reference](wiki/Playlist-and-Stretch.md) — Deep dive on clip types and STFT compilation.
- [Plugins & Workflow Reference](wiki/Plugins-and-Workflow.md) — Scanner architecture, sandbox IPC, and diagnostic logs.
- [Recording & Export Reference](wiki/Recording-and-Export.md) — Lock-free ring buffer and offline bounce internals.

## Directories, Plugin Paths & Blacklist

- **Paths Manager (`:paths`)**: Manage Plugin Search Paths, Sample Roots, and default Recordings/Export directories in `~/.config/LeeOsDAW/paths.json` (with automatic migration from legacy `browser_roots.json`). See [navigate-and-customize.md](workflows/navigate-and-customize.md), [use-plugins.md](workflows/use-plugins.md), and [record-and-export.md](workflows/record-and-export.md).
- **Unified Directory Picker**: Keyboard-first Neovim-style tree picker (`Enter` on `./` or `Space`/`Ctrl-Enter` to confirm, `Ctrl-o` native OS folder dialog fallback) used by `:paths`, `:scan!`, `:browser!`, `:roots add`, and `:pluginpaths add`.
