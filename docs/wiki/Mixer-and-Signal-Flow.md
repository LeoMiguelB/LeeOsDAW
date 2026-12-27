# Mixer & Signal Flow

This page explains how sound travels through LeeOsDAW—in plain English, without heavy DSP jargon—so you can route drums, build submixes, and keep your mix clean.

---

## 1. The Audio Path: Channel Rack → Inserts → Master

Every sound you trigger (from the step sequencer, QWERTY `PLAY` mode, or a MIDI keyboard) follows a clear left-to-right path:

```mermaid
flowchart LR
    subgraph Rack["Channel Rack (up to 32)"]
        Ch1["1: Kick"]:::ch
        Ch2["2: Snare"]:::ch
        Ch3["3: Hat"]:::ch
        Ch4["4: 808 (Cut Self)"]:::ch
    end

    subgraph Inserts["Mixer Inserts (1..16)"]
        Ins1["Insert 1"]:::ins
        Ins2["Insert 2"]:::ins
        Ins3["Insert 3"]:::ins
        Ins4["Insert 4"]:::ins
        Ins5["Insert 5<br/>(Drum Bus)"]:::bus
    end

    subgraph Output["Master & Hardware"]
        Master["Master Bus (M)<br/>32-bit Float Sum"]:::master
        Out["Stereo Audio Output"]:::out
    end

    Ch1 -->|"I1"| Ins1
    Ch2 -->|"I2"| Ins2
    Ch3 -->|"I3"| Ins3
    Ch4 -->|"I4"| Ins4

    Ins1 --> Ins5
    Ins2 --> Ins5
    Ins5 -->|"PDC-aligned"| Master
    Ins3 -->|"PDC-aligned"| Master
    Ins4 -->|"PDC-aligned"| Master
    Master --> Out

    classDef ch fill:#ddf4ff,stroke:#0969da,color:#0550ae;
    classDef ins fill:#fbefff,stroke:#8250df,color:#512a97;
    classDef bus fill:#fff8c5,stroke:#d4a72c,color:#24292f;
    classDef master fill:#ffebe9,stroke:#cf222e,color:#a40e26;
    classDef out fill:#dafbe1,stroke:#1a7f37,color:#116329;
```

- **Default setup:** On startup, Channels `1`–`4` route to Inserts `1`–`4`, and all 16 Inserts route directly to **Master (`M`)**.
- **Flexible routing:**
  - Press `<` / `>` in the Channel Rack (or run `:route 1 ins5`) to change which insert a channel feeds. You can even route a channel straight to `master` (`M`).
  - Run `:route ins1 ins5` to route one mixer insert into another insert, creating a **submix / group bus** (like a Drum Bus) with one master fader for all your drums.

---

## 2. Why `Cut Self` Matters (Clean 808s & Hi-Hats)

Each channel in LeeOsDAW is **polyphonic** (up to 16 simultaneous voices), which is great for chords or overlapping cymbal crashes.

However, for long sub-bass **808s** or rapid **hi-hats**, letting two notes overlap creates phase mud and booming low-end buildup.

- When **`Cut Self`** (`C`) is **ON** for a channel, triggering a new note immediately chokes (stops) any previously ringing note on that same channel.
- Channel 4 (**808**) starts with **`Cut Self` ON** by default.
- Toggle it anytime with:
  - **`c`** in `NORMAL` mode (Channel Rack)
  - Clicking the **`C`** button on the channel row
  - Running `:cutself <ch> on|off|toggle`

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

All internal summing across channels, inserts, submix buses, and the Master bus runs in **32-bit floating point**.

- **What this means for you:** Pushing an intermediate insert hot won't hard-clip inside the mixer graph—you can pull the Master fader down (`:vol master -3`) to recover clean headroom before audio hits your sound card.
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

Whenever a mixer node introduces processing latency (such as look-ahead limiters or linear-phase EQs coming in Phase 2), parallel paths can drift out of sync by a few milliseconds, causing hollow phase cancellation.

LeeOsDAW's mixer graph already includes **automatic sample-accurate PDC**:
1. It computes the longest latency path arriving at every bus and at Master.
2. It automatically inserts exact sample delay lines on faster parallel edges so every branch arrives **perfectly phase-aligned** at the summing point.

---

**Navigation:** [Wiki Home](Home.md) | [Getting Started](Getting-Started.md) | [Modes & Keybindings](Modes-and-Keybindings.md) | [Ex Commands Reference](Ex-Commands-Reference.md)
