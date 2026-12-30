---
title: Mix, Route & Sidechain
description: Balance faders and pan, mute/solo cleanly, group drums into a submix bus, add pre/post parallel sends, and set up zero-bleed sidechain ducking.
keywords: [mix, mixer, fader, volume, gain, vol, pan, stereo, reset, mute, solo, route, bus, submix, group, send, rmsend, pre, post, parallel, reverb, sidechain, duck, automation, arm, scroll, pdc, latency, cycle, feedback]
---

# Mix, Route & Sidechain

Shape your mix in the **16-insert DAG Mixer** (`M` Master + Inserts `1`–`16`). All internal summing is 32-bit float with automatic multi-path Plugin Delay Compensation (PDC) and feedback-loop protection.

## Quick Path

| Task | Where | Keys / Command |
| :--- | :--- | :--- |
| Focus the Mixer | Anywhere (`NORMAL` / `VISUAL`) | `Ctrl-w l` (or click any strip) |
| Switch / scroll mixer strips | Mixer (`NORMAL` / mouse) | `h` / `l` (`0`/`^` Master, `$` Insert 16), mouse wheel scrolls horizontally when narrow |
| Adjust / reset volume (`±0.5 dB`) | Mixer `j`/`k`, Rack `-`/`=`, or drag fader | `:vol <target> <-60..+6>`; double-click or `Alt+click` resets to `0.0 dB` (drags coalesce to 1 undo step) |
| Manage 8-slot FX inspector | Mixer (`NORMAL` / mouse) | `g1`–`g8`/`Ctrl-j`/`Ctrl-k` select, empty slot click / right-click **Add FX Plugin...** / `a` / `Enter` (**Effects** picker), `b` bypass, `x` remove, `J`/`K` reorder, `go` open, `gr` reload |
| Adjust / reset stereo pan (`±0.05`) | Mixer / Rack / PR (`NORMAL` / mouse) | `[[` / `]]`, drag pan bar, `:pan <target> <-1..+1>`; double-click or `Alt+click` resets to `0.0` |
| Mute / Solo | Mixer / Rack (`NORMAL`) | `m` / `s` (or `M` / `S` buttons) |
| Route channel to insert | Channel Rack (`NORMAL`) | `<` / `>` or `:route <ch> <dest>` |
| Group inserts into a bus | Anywhere (`COMMAND`) | `:route <insU> <insV\|master>` |
| Parallel send / remove send | Anywhere (`COMMAND` / strip menu) | `:send <insU> <dest> <dB> [pre\|post]`, `:rmsend <from> <to>` (or right-click strip) |
| Zero-bleed sidechain | Anywhere (`COMMAND`) | `:sidechain <insU> <insV>` |
| Arm strip / create automation | Mixer (right-click strip) | Right-click strip: **Arm/Disarm**, **Create Automation Clip (Gain/Pan)**, **Remove Send** |

---

## Common Workflows

### 1. Balance levels, pan & mute/solo
1. Press **`Ctrl-w l`** to jump to the **Mixer** (or click a strip).
2. Move across strips with `h` / `l` (`M`, `1`..`16`).
3. Nudge volume with `j` / `k` (or `-` / `=`, counts like `6=` for `+3.0 dB`), or drag the fader vertically (`Alt+click` or double-click resets to `0.0 dB`).
4. Pan left/right with **`[[` / `]]`** or drag the strip's pan bar (`Alt+click` or double-click resets to center; constant-power curve).
5. Press **`m`** to mute or **`s`** to solo. Soloing an insert routed into a submix bus automatically keeps that downstream bus open.
6. Each strip shows compact status badges: red **`REC`** arm dot, bus target (`->I5`), send count (`S:2`), and sidechain (`SC`). Right-click a strip to arm/disarm, create Gain/Pan automation clips, or remove a send (`:rmsend <from> <to>`). When narrowed, scroll strips horizontally with the mouse wheel.

### 2. Group drums into a submix bus
Route Kick (`ins1`), Snare (`ins2`), and Hat (`ins3`) into Insert 5 (`Drum Bus`), then drop a glue compressor on `ins5`:
```text
:route ins1 ins5
:route ins2 ins5
:route ins3 ins5
:fx ins5 Compressor
:vol ins5 -3.0
```
To reset a strip back to Master: `:route ins1 master`.

### 3. Add a reverb send (`post`) or parallel compression (`pre`)
`:send` adds a parallel branch *without* disconnecting the source strip's main route:
- **Post-fader (default)** — follows the source fader (best for reverb/delay):
  ```text
  :fx ins10 Reverb
  :send ins2 ins10 -6.0 post
  ```
- **Pre-fader** — tapped before the source fader (best for parallel compression or cue mixes):
  ```text
  :fx ins11 Compressor
  :send ins1 ins11 0.0 pre
  ```

### 4. Sidechain ducking (zero bleed)
Duck an 808 or pad on `ins4` whenever the Kick on `ins1` hits—with zero Kick audio leaking into `ins4`'s output:
```text
:fx ins4 Compressor
:sidechain ins1 ins4
```

---

## Tips
- **Counted fader/pan motions & `g1`–`g8` FX selection:** Direct FX slot selection lives on **`g1`–`g8`** so Vim numeric counts (`20j`, `12k`, `20]]`) work unobstructed. Use **`Ctrl-u` / `Ctrl-d`** (`±6 dB`), **`r`** (`0.0 dB` unity), **`M`** (`-60 dB` / `-inf`), **`<` / `>`** (`±0.25` counted pan), and **`C`** (center pan).
- **Accidentally create a feedback loop?** LeeOsDAW rejects cycles across `:route`, `:send`, and `:sidechain`, shows an error in the statusline, and leaves your working mix playing uninterrupted.
- **Latency-heavy FX plugins:** Automatic PDC sample-aligns main routes, parallel sends, and sidechain keys whenever you load, remove, bypass, or reroute FX.
- **Peak meter colors:** Green `<= 60%`, Yellow `> 60%`, Red `> 85%`.

## Related
- [Use & Recover Plugins](use-plugins.md)
- [Record & Export](record-and-export.md)
- [Mixer & Signal Flow Deep Reference](../wiki/Mixer-and-Signal-Flow.md)
