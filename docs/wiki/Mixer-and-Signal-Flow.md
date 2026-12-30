# Mixer & Signal Flow

This page explains how sound travels through LeeOsDAW—in plain English, without heavy DSP jargon—so you can route drums, chain FX plugins, build submixes, set up parallel sends & sidechain ducking, and keep your mix phase-accurate and clean.

---

## 1. The Audio Path: Sources → Insert FX → Sends / Sidechain → Master

Every sound in LeeOsDAW—whether triggered by the **Channel Rack**, the **960 PPQN Piano Roll**, **Playlist Audio Clips**, QWERTY `PLAY` mode, or a MIDI keyboard—flows left-to-right through the **16-Insert DAG Mixer**:

```mermaid
flowchart LR
    subgraph Sources["Sound Sources"]
        Ch1["1: Kick (Sampler)"]:::ch
        Ch2["2: Snare (Sampler)"]:::ch
        Ch4["4: 808 (Cut Self + Slide)"]:::ch
        Ch5["5: Lead (CLAP/VST3/LV2 Synth)"]:::synth
        AudioClip["Playlist Audio Clip<br/>(Optional STFT Stretch)"]:::clip
    end

    subgraph Inserts["Mixer Inserts (1..16) — 8 FX Slots Each"]
        Ins1["Insert 1 (Kick)<br/>FX 1..8 → Pre Tap → Fader/Pan"]:::ins
        Ins2["Insert 2 (Snare)<br/>FX 1..8 → Pre Tap → Fader/Pan"]:::ins
        Ins4["Insert 4 (808)<br/>Sidechain Comp → Fader/Pan"]:::ins
        Ins5["Insert 5 (Drum Bus)<br/>FX 1..8 → Fader/Pan"]:::bus
        Ins10["Insert 10 (Reverb Send)<br/>FX 1..8 → Fader/Pan"]:::send
    end

    subgraph Output["Master &amp; Hardware"]
        Master["Master Bus (M)<br/>32-bit Float Sum → FX 1..8 → Fader"]:::master
        Out["Stereo Audio Output / Offline Bounce"]:::out
    end

    Ch1 -->|"I1"| Ins1
    Ch2 -->|"I2"| Ins2
    Ch4 -->|"I4"| Ins4
    Ch5 -->|"Master"| Master
    AudioClip -->|"I5"| Ins5

    Ins1 -->|"main route"| Ins5
    Ins2 -->|"main route"| Ins5
    Ins2 -.->|"post-fader send (-6 dB)"| Ins10
    Ins1 -.->|"zero-bleed sidechain key"| Ins4

    Ins5 -->|"PDC-aligned"| Master
    Ins4 -->|"PDC-aligned"| Master
    Ins10 -->|"PDC-aligned"| Master
    Master --> Out

    classDef ch fill:#ddf4ff,stroke:#0969da,color:#0550ae;
    classDef synth fill:#e6ffec,stroke:#1a7f37,color:#116329;
    classDef clip fill:#e0f7fa,stroke:#00838f,color:#006064;
    classDef ins fill:#fbefff,stroke:#8250df,color:#512a97;
    classDef bus fill:#fff8c5,stroke:#d4a72c,color:#24292f;
    classDef send fill:#fff0f6,stroke:#c41d7f,color:#780650;
    classDef master fill:#ffebe9,stroke:#cf222e,color:#a40e26;
    classDef out fill:#dafbe1,stroke:#1a7f37,color:#116329;
```

- **Default setup:** On startup, Channels `1`–`4` route to Inserts `1`–`4`, and all 16 Inserts route directly to **Master (`M`)**.
- **Flexible main routing:**
  - Press `<` / `>` in the Channel Rack (or run `:route 1 ins5`) to change which insert a channel feeds. You can even route a channel straight to `master` (`M`).
  - Run `:route ins1 ins5` to route one mixer insert into another insert, creating a **submix / group bus** (like a Drum Bus) with shared FX and one master fader for all your drums.
- **Per-Strip FX Chains:** Every insert (`ins1`..`ins16`) and the `master` bus supports up to **8 serial FX plugin slots** (`CLAP`, `VST3`, or `LV2`). The **8-slot FX inspector column** on the right side of the Mixer pane displays the focused strip's plugin name, bypass LED, and crashed badge (`[!]`):
  - **Add FX Plugin:** Click any **empty FX slot**, right-click any slot → **Add FX Plugin...**, or press **`a`** / **`Enter`** on an empty slot to open the Fuzzy Palette pre-filtered to **Effects** (`CLAP`/`VST3`/`LV2` badges; `Enter` appends to the focused strip). You can also use `/` or `:fx <insN|master> <query>`.
  - **Mouse:** Click occupied slot body to select & open GUI, click bypass LED to toggle bypass, right-click for Add FX Plugin... / Open GUI / Toggle Bypass / Move Up / Move Down / Remove.
  - **Keyboard (`NORMAL` in Mixer):** `g1`–`g8` or `Ctrl-j`/`Ctrl-k` select FX slot (leaving bare `1`–`8` free for numeric counts like `20j`), `a` / `Enter` on empty slot opens FX picker, `b` toggle bypass, `x` remove, `J`/`K` reorder down/up (`cmd::ReorderMixerFx`), `go` open GUI, `gr` reload.
  - **Ex commands:** `:fx ins1 <query>`, `:bypass ins1 <1..8>`, `:rmfx ins1 <1..8>`, `:param`.
- **Coalesced Fader & Pan Undo:** Continuous mouse drags on Mixer faders and pan bars (and Transport Bar BPM drags) capture one pre-drag snapshot on `mouseDown`, apply live updates without pushing intermediate snapshots during `mouseDrag`, and commit a single undo entry on `mouseUp`.
- **Double-Click / `Alt+Click` Resets:** Double-click or `Alt+click` any fader to reset to `0.0 dB`, or any pan bar to reset to `0.0` (center), as an undoable edit.
- **Strip Badges, Context Menu & Horizontal Scroll:** Each strip displays a red `REC` arm dot when armed, compact route/send/sidechain badges (`->I5`, `S:2`, `SC`), and a right-click menu for **Arm/Disarm**, **Create Automation Clip (Gain/Pan)**, and **Remove Send**. When the Mixer pane is narrowed alongside the 8-slot FX inspector, scroll horizontally with the mouse wheel or let keyboard navigation auto-follow the selected strip.
- **Removing Sends (`:rmsend`):** Run `:rmsend <insU> <insV|master>` (undoable) to remove send, sidechain, or route edges. Removing a non-Master route that leaves an insert with no audio output restores a default `0 dB` Master route, while attempting to remove an insert's sole Master route is rejected.

---

## 2. Parallel Sends (Pre-Fader & Post-Fader)

While `:route` changes an insert's primary output destination, **`:send`** adds a **weighted parallel branch** from one insert to another (or to Master) without disconnecting its main route.

```text
:send <insU> <insV|master> <gainDb> [pre|post]
```

### When to Use `post` vs. `pre`
- **Post-Fader (`post`, default):** Tapped *after* the source strip's fader and pan. If you pull the Snare fader down, its reverb send drops proportionally so the wet/dry balance stays natural.
  ```text
  :fx ins10 Reverb
  :send ins2 ins10 -6.0 post
  ```
- **Pre-Fader (`pre`):** Tapped right *after* the source strip's FX chain, *before* the strip fader and pan. Even if you pull the dry strip fader all the way down, the pre-fader send keeps feeding full signal—perfect for **parallel (New York) drum compression**, **reverb throws**, or **cue mixes**.
  ```text
  :fx ins11 Compressor
  :send ins1 ins11 0.0 pre
  ```

---

## 3. Zero-Bleed Sidechain Routing

Want your 808 or synth pad to pump cleanly out of the way whenever the Kick hits—without hearing the Kick leak into the 808 strip? Use **`:sidechain`**:

```text
:sidechain <insU> <insV>
```

Example:
```text
:fx ins4 Compressor
:sidechain ins1 ins4
```

- Audio from `ins1` (Kick) is summed into `ins4`'s dedicated **auxiliary sidechain bus** and passed directly to the sidechain input of `ins4`'s FX plugins.
- **Zero audio bleed:** The sidechain key signal is *never* added to `ins4`'s main audible stereo output.
- **Full PDC alignment:** If `ins1` or `ins4` has upstream latency, LeeOsDAW aligns the sidechain key to the exact sample so ducking happens dead-on the transient.

---

## 4. Why `Cut Self` Matters (Clean 808s & Hi-Hats)

Each sampler channel in LeeOsDAW is **polyphonic** (up to 16 simultaneous voices), which is great for chords or overlapping cymbal crashes.

However, for long sub-bass **808s** or rapid **hi-hats**, letting two notes overlap creates phase mud and booming low-end buildup.

- When **`Cut Self`** (`C`) is **ON** for a channel, triggering a new note immediately chokes (stops) any previously ringing note on that same channel.
- Channel 4 (**808**) starts with **`Cut Self` ON** by default.
- Toggle it anytime with **`c`** in `NORMAL` mode (Channel Rack), clicking the **`C`** button on the channel row, or running `:cutself <ch> on|off|toggle`.

> **Tip:** Combining **`Cut Self`** with **Piano Roll Slide notes** (`S`) gives you classic tight, gliding trap 808s!

---

## 5. Constant-Power Panning, Smooth Faders & Automation

- **Constant-Power Panning (`-1.0` L to `+1.0` R):** As you pan a sound left or right, LeeOsDAW uses an equal-power curve so the sound stays at a consistent perceived volume across the stereo field instead of dipping in the center.
- **Zipper-Free Smoothing:** Both volume (`-60.0 dB` to `+6.0 dB`) and pan changes—whether adjusted by keyboard (`-`/`=`/`[`/`]`), mouse drag, or **Playlist Automation Clips** (`:auto`)—are smoothed in the audio engine so you never hear clicks or pops.

---

## 6. Mute & Solo Propagation

- **Mute (`m` or `M` button):** Silences that channel or mixer strip immediately.
- **Solo (`s` or `S` button):** Silences all other strips so you can focus on what you're hearing.
- **Smart Submix Soloing:** If you route Insert 1 (`Kick`) into Insert 5 (`Drum Bus`) and **Solo Insert 1**, LeeOsDAW automatically keeps Insert 5 (and any downstream bus on the path to Master) open so you actually hear your soloed Kick!
- **Master Strip:** Soloing an insert never silences the Master bus, though muting Master directly mutes the entire mix.

---

## 7. 32-Bit Float Headroom & Metering

All internal summing across channels, inserts, FX chains, parallel sends, submix buses, and the Master bus runs in **32-bit floating point**.

- **What this means for you:** Pushing an intermediate insert hot won't hard-clip inside the mixer graph—you can pull the Master fader down (`:vol master -3`) or place a limiter on Master (`:fx master Limiter`) to control final output cleanly.
- **Peak Meters:** Each mixer strip displays live stereo **L / R** peak meters:
  - **Green:** Normal healthy level (`<= 60%`)
  - **Yellow:** Hot signal (`> 60%`)
  - **Red:** Approaching full scale (`> 85%`)

---

## 8. Safe Routing: DAG Cycle Rejection

Behind the scenes, the Mixer is compiled into a **Directed Acyclic Graph (DAG)**—meaning audio always flows forward and can never loop back into itself.

This applies to **main routes (`:route`), parallel sends (`:send`), AND sidechain edges (`:sidechain`)**. If you accidentally type a feedback loop, such as:
```text
:route ins1 ins1          # Self-loop
:route ins1 ins2
:send ins2 ins1 -6 post   # Cycle via send: 1 -> 2 -> 1
```
LeeOsDAW detects the cycle immediately, **rejects the bad route**, displays an error in the statusline, and keeps your previous working mix playing without a single glitch.

---

## 9. Automatic Multi-Path Plugin Delay Compensation (PDC)

Whenever a mixer FX plugin introduces processing latency (such as a look-ahead limiter, linear-phase EQ, or oversampled saturator), parallel paths can drift out of sync by a few milliseconds, causing hollow phase cancellation or smeared drum transients.

LeeOsDAW's mixer graph performs **automatic sample-accurate PDC** across **every** edge type (`PostFader`, `PreFader`, and `Sidechain`) whenever you load, remove, bypass, or re-route an FX plugin:
1. Each mixer strip sums the reported latency of all active (non-bypassed) plugins in its FX chain.
2. The DAG computes the longest latency path arriving at every submix bus, parallel send destination, sidechain target, and Master.
3. Exact sample delay lines are automatically inserted on faster parallel branches so dry signals, wet parallel sends, and sidechain keys all arrive **perfectly phase-aligned**—swapped lock-free with zero audio-thread allocations.

---

## 10. Mixer Counted Motions, `g1`–`g8` FX Selection & Extreme Shortcuts

- **Direct FX slot selection**: moved from bare `1`–`8` to **`g1`–`g8`** so Vim numeric counts (`20j`, `12k`, `20]]`) accumulate unobstructed on Mixer strips.
- **Coarse fader**: `Ctrl-u` / `Ctrl-d` nudges the focused strip by `±6.0 dB` (counted).
- **Fader extremes**: `r` resets to `0.0 dB` unity; `M` drops to `-60.0 dB` (`-inf`).
- **Panning shortcuts**: `<` / `>` nudge pan by `±0.25` (counted); `C` resets pan to `0.0` (Center).

---

**Navigation:** [Wiki Home](Home.md) | [Getting Started](Getting-Started.md) | [Modes & Keybindings](Modes-and-Keybindings.md) | [Piano Roll](Piano-Roll.md) | [Playlist & Stretch](Playlist-and-Stretch.md) | [Plugins & Workflow](Plugins-and-Workflow.md) | [Recording & Export](Recording-and-Export.md) | [Ex Commands Reference](Ex-Commands-Reference.md)
