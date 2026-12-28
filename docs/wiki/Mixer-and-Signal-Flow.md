# Mixer & Signal Flow

This page explains how sound travels through LeeOsDAW—in plain English, without heavy DSP jargon—so you can route drums, chain FX plugins, build submixes, and keep your mix phase-accurate and clean.

---

## 1. The Audio Path: Channel Rack → Insert FX Chains → Master

Every sound you trigger (from the step sequencer, the 960 PPQN Piano Roll, QWERTY `PLAY` mode, or a MIDI keyboard) follows a clear left-to-right path:

```mermaid
flowchart LR
    subgraph Rack["Channel Rack (up to 32 Channels)"]
        Ch1["1: Kick (Sampler)"]:::ch
        Ch2["2: Snare (Sampler)"]:::ch
        Ch3["3: Hat (Sampler)"]:::ch
        Ch4["4: 808 (Cut Self + Slide)"]:::ch
        Ch5["5: Lead (CLAP/VST3/LV2 Synth)"]:::synth
    end

    subgraph Inserts["Mixer Inserts (1..16) — Up to 8 FX Slots Each"]
        Ins1["Insert 1<br/>FX 1..8 → Fader/Pan"]:::ins
        Ins2["Insert 2<br/>FX 1..8 → Fader/Pan"]:::ins
        Ins3["Insert 3<br/>FX 1..8 → Fader/Pan"]:::ins
        Ins4["Insert 4<br/>FX 1..8 → Fader/Pan"]:::ins
        Ins5["Insert 5 (Drum Bus)<br/>FX 1..8 → Fader/Pan"]:::bus
    end

    subgraph Output["Master &amp; Hardware"]
        Master["Master Bus (M)<br/>32-bit Float Sum → FX 1..8 → Fader"]:::master
        Out["Stereo Audio Output"]:::out
    end

    Ch1 -->|"I1"| Ins1
    Ch2 -->|"I2"| Ins2
    Ch3 -->|"I3"| Ins3
    Ch4 -->|"I4"| Ins4
    Ch5 -->|"I5 / Master"| Master

    Ins1 --> Ins5
    Ins2 --> Ins5
    Ins5 -->|"PDC-aligned"| Master
    Ins3 -->|"PDC-aligned"| Master
    Ins4 -->|"PDC-aligned"| Master
    Master --> Out

    classDef ch fill:#ddf4ff,stroke:#0969da,color:#0550ae;
    classDef synth fill:#e6ffec,stroke:#1a7f37,color:#116329;
    classDef ins fill:#fbefff,stroke:#8250df,color:#512a97;
    classDef bus fill:#fff8c5,stroke:#d4a72c,color:#24292f;
    classDef master fill:#ffebe9,stroke:#cf222e,color:#a40e26;
    classDef out fill:#dafbe1,stroke:#1a7f37,color:#116329;
```

- **Default setup:** On startup, Channels `1`–`4` route to Inserts `1`–`4`, and all 16 Inserts route directly to **Master (`M`)**.
- **Flexible routing:**
  - Press `<` / `>` in the Channel Rack (or run `:route 1 ins5`) to change which insert a channel feeds. You can even route a channel straight to `master` (`M`).
  - Run `:route ins1 ins5` to route one mixer insert into another insert, creating a **submix / group bus** (like a Drum Bus) with shared FX and one master fader for all your drums.
- **Per-Strip FX Chains:** Every insert (`ins1`..`ins16`) and the `master` bus supports up to **8 serial FX plugin slots** (`CLAP`, `VST3`, or `LV2`). Add effects with `:fx ins1 <query>`, bypass with `:bypass ins1 <1..8>`, remove with `:rmfx ins1 <1..8>`, tweak headlessly with `:param`, or pop out the native GUI with `go`.

---

## 2. Why `Cut Self` Matters (Clean 808s & Hi-Hats)

Each sampler channel in LeeOsDAW is **polyphonic** (up to 16 simultaneous voices), which is great for chords or overlapping cymbal crashes.

However, for long sub-bass **808s** or rapid **hi-hats**, letting two notes overlap creates phase mud and booming low-end buildup.

- When **`Cut Self`** (`C`) is **ON** for a channel, triggering a new note immediately chokes (stops) any previously ringing note on that same channel.
- Channel 4 (**808**) starts with **`Cut Self` ON** by default.
- Toggle it anytime with:
  - **`c`** in `NORMAL` mode (Channel Rack)
  - Clicking the **`C`** button on the channel row
  - Running `:cutself <ch> on|off|toggle`

> **Tip:** Combining **`Cut Self`** with **Piano Roll Slide notes** (`S`) gives you classic tight, gliding trap 808s!

---

## 3. Constant-Power Panning & Smooth Faders

- **Constant-Power Panning (`-1.0` L to `+1.0` R):** As you pan a sound left or right, LeeOsDAW uses an equal-power curve so the sound stays at a consistent perceived volume across the stereo field instead of dipping in the center.
- **Zipper-Free Smoothing:** Both volume (`-60.0 dB` to `+6.0 dB`) and pan changes are smoothed sample-by-sample in the audio engine, so dragging faders or tapping `-`/`=`/`[`/`]` during playback never produces clicks or pops.

---

## 4. Mute & Solo Propagation

- **Mute (`m` or `M` button):** Silences that channel or mixer strip immediately.
- **Solo (`s` or `S` button):** Silences all other strips so you can focus on what you're hearing.
- **Smart Submix Soloing:** If you route Insert 1 (`Kick`) into Insert 5 (`Drum Bus`) and **Solo Insert 1**, LeeOsDAW automatically keeps Insert 5 (and any downstream bus on the path to Master) open so you actually hear your soloed Kick!
- **Master Strip:** Soloing an insert never silences the Master bus, though muting Master directly mutes the entire mix.

---

## 5. 32-Bit Float Headroom & Metering

All internal summing across channels, inserts, FX chains, submix buses, and the Master bus runs in **32-bit floating point**.

- **What this means for you:** Pushing an intermediate insert hot won't hard-clip inside the mixer graph—you can pull the Master fader down (`:vol master -3`) or place a limiter on Master (`:fx master Limiter`) to control final output cleanly.
- **Peak Meters:** Each mixer strip displays live stereo **L / R** peak meters:
  - **Green:** Normal healthy level (`<= 60%`)
  - **Yellow:** Hot signal (`> 60%`)
  - **Red:** Approaching full scale (`> 85%`)

---

## 6. Safe Routing: DAG Cycle Rejection

Behind the scenes, the Mixer is compiled into a **Directed Acyclic Graph (DAG)**—meaning audio always flows forward and can never loop back into itself.

If you accidentally type a feedback loop, such as:
```text
:route ins1 ins1          # Self-loop
:route ins1 ins2
:route ins2 ins1          # Cycle: 1 -> 2 -> 1
```
LeeOsDAW detects the cycle immediately, **rejects the bad route**, displays an error in the statusline, and keeps your previous working mix playing without a single glitch.

---

## 7. Automatic Plugin Delay Compensation (PDC)

Whenever a mixer FX plugin introduces processing latency (such as a look-ahead limiter, linear-phase EQ, or oversampled saturator), parallel paths can drift out of sync by a few milliseconds, causing hollow phase cancellation or smeared drum transients.

LeeOsDAW's mixer graph performs **automatic sample-accurate PDC** every time you load, remove, bypass, or re-route an FX plugin:
1. Each mixer strip sums the reported latency of all active (non-bypassed) plugins in its FX chain.
2. The DAG computes the longest latency path arriving at every submix bus and at Master.
3. Exact sample delay lines are automatically inserted on faster parallel edges so every branch arrives **perfectly phase-aligned** at the summing point—all swapped lock-free with zero audio-thread allocations.

---

**Navigation:** [Wiki Home](Home.md) | [Getting Started](Getting-Started.md) | [Modes & Keybindings](Modes-and-Keybindings.md) | [Piano Roll](Piano-Roll.md) | [Plugins & Workflow](Plugins-and-Workflow.md) | [Ex Commands Reference](Ex-Commands-Reference.md)
