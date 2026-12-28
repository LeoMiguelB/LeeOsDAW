# Welcome to the LeeOsDAW Wiki

LeeOsDAW is a beat-making, melody-writing, and mixing DAW designed for **flow**. Whether you live on the keyboard or love clicking in patterns and melodies with a mouse, LeeOsDAW keeps everything visible in one docked workspace with zero nested menus.

---

## The Core Mental Model

If you understand five simple ideas, you already understand LeeOsDAW:

1. **Channel Rack + Piano Roll + Mixer (FL-style):**
   - Your **Channel Rack** holds up to 32 channels (`Kick`, `Snare`, `Hat`, `808`, synths, ...), each powered by either a built-in **polyphonic sample player** or a **CLAP / VST3 / LV2 instrument plugin**.
   - Program drums quickly on the 16th-note **Step Grid** (`1..64` steps), or press **`gp`** to open the **960 PPQN Piano Roll** for chords, melodies, and FL-style **Slide** notes.
   - Each channel routes into a **Mixer Insert** (`I1`..`I16`) or directly to the **Master** bus (`M`). Every insert (and Master) holds up to **8 FX plugin slots** and can route into *other* inserts to build drum buses or submixes with automatic Plugin Delay Compensation (PDC).
2. **Modal Editing (Vim-style):**
   - Just like Vim, the keyboard changes role depending on your current mode (`NORMAL`, `INSERT`, `PLAY`, `VISUAL`, `COMMAND`, `PALETTE`).
   - Lost? Hit **`Esc`** at any time. It always brings you safely back to `NORMAL` mode, closes overlays, and stops any stuck QWERTY notes.
3. **Instant Search & Safe Iteration:**
   - Press **`/`** from `NORMAL` mode to open the **Fuzzy Palette** and jump straight to any action, plugin, parameter, or sample.
   - Experiment fearlessly with **128-step Undo/Redo** (`u` / `Ctrl-r`) and human-readable **`.leeos` JSON project Save/Load** (`:w` / `:e`).
4. **Always-Live MIDI:**
   - Plug in a USB/MIDI controller and play notes immediately—in *any* mode. Incoming MIDI always plays the channel currently highlighted by your cursor in the Channel Rack or Piano Roll.
5. **Full Mouse Parity:**
   - Every essential control works with the mouse too: click steps or Piano Roll notes, drag faders, click `M`/`S`/`C` buttons, or drag the BPM readout up and down. Clicking any pane automatically syncs your keyboard focus and cursor there.

---

## Workspace Layout

```mermaid
flowchart TB
    subgraph Window["LeeOsDAW Single-Window Docked Workspace"]
        Transport["Transport Bar (Top)<br/>Play/Stop • BPM (- / + / drag) • Bar:Beat:Step • CPU %"]:::bar

        subgraph MainArea["Docked Panes (Ctrl-w h / j / k / l / w)"]
            direction LR
            Browser["Browser Pane (Optional: gb / :browser)<br/>Samples &amp; Scanned Plugins"]:::browser
            subgraph Center["Sequencer Stack"]
                direction TB
                Rack["Channel Rack (Up to 32 Channels)<br/>Sample or Instrument Plugin • Target Insert (M / I1..I16)<br/>Mute (M) • Solo (S) • Cut Self (C) • Step Grid (1..64)"]:::rack
                PianoRoll["Piano Roll Pane (Optional: gp / :pr)<br/>960 PPQN Grid • Velocity • FL-Style Slide Notes<br/>Transpose &amp; Quantize"]:::pr
                Rack -.->|"per-channel notes"| PianoRoll
            end
            Mixer["Mixer Pane (Right)<br/>Master (M) + Inserts 1..16<br/>8 FX Slots / Strip • Stereo Peak Meters<br/>Faders (-60..+6 dB) • Mute / Solo • Pan"]:::mixer
            Browser -.->|"load sample / plugin"| Rack
            Rack -->|"channel audio"| Mixer
        end

        Overlay["Floating Overlays<br/>Fuzzy Palette (/) • Pop-Out Plugin GUI (go)"]:::overlay
        Status["Statusline Bar (Bottom)<br/>Mode Badge • Focused Pane • Cursor Coords • Count / :Command • Audio &amp; MIDI Status"]:::bar
    end

    Transport --- MainArea
    MainArea --- Overlay
    Overlay --- Status

    classDef bar fill:#1e222a,stroke:#5c6370,color:#e5e9f0;
    classDef browser fill:#1f2a24,stroke:#98c379,color:#e5e9f0;
    classDef rack fill:#1a2634,stroke:#61afef,color:#e5e9f0;
    classDef pr fill:#2a241a,stroke:#e5c07b,color:#e5e9f0;
    classDef mixer fill:#241e30,stroke:#c678dd,color:#e5e9f0;
    classDef overlay fill:#2c1e24,stroke:#e06c75,color:#e5e9f0;
```

### What Each Area Shows
- **Transport Bar (top):** Play/Stop button, `-`/`+` and vertically draggable `BPM` readout, current `Bar:Beat:Step` position, and real-time audio `CPU %`.
- **Browser (optional left dock, `gb`):** Browse local sample directories and scanned CLAP/VST3/LV2 plugins without leaving the workspace.
- **Channel Rack (center-top):** Channel number (`1..32`), name, sample or hosted instrument plugin, target mixer insert (`M` or `I1`–`I16`), `M`ute / `S`olo / `C`ut-Self toggles, and step buttons grouped in 4-step beats.
- **Piano Roll (optional center-bottom dock, `gp`):** Full 960 PPQN melodic editor for the currently focused channel, supporting chords, velocity, and FL-style Slide notes.
- **Mixer (right):** Master strip (`M`) plus 16 Insert strips (`1`–`16`), each with up to 8 FX slots, stereo L/R peak meters, a fader (`-60 dB` to `+6 dB`), `M`ute / `S`olo buttons, and a stereo Pan bar.
- **Statusline (bottom):** Color-coded mode badge (`NORMAL`, `INSERT`, `PLAY`, `VISUAL`, `COMMAND`, `PALETTE`), focused pane, exact cursor coordinate, pending count or `:command` input, status/error messages, and Audio/MIDI device status.

---

## Wiki Table of Contents

| Guide | What You'll Learn |
| :--- | :--- |
| **[Getting Started](Getting-Started.md)** | Build & run LeeOsDAW, then make your first beat, 808 slide melody, and saved project in 60 seconds. |
| **[Modes & Keybindings](Modes-and-Keybindings.md)** | All 6 modes, `Ctrl-w` & `g` navigation, counts, visual editing, and the 2-row QWERTY piano. |
| **[Piano Roll](Piano-Roll.md)** | 960 PPQN note entry, resizing, velocity nudging, visual transpose/quantize, and FL-style Slide portamento. |
| **[Plugins & Workflow](Plugins-and-Workflow.md)** | Crash-isolated plugin scanning, CLAP/VST3/LV2 instruments & FX, `/` Fuzzy Palette, Browser, Undo/Redo, and `.leeos` Save/Load. |
| **[Ex Commands Reference](Ex-Commands-Reference.md)** | Complete reference for all 20 `:` commands, syntax, ranges, and copy-pasteable examples. |
| **[Mixer & Signal Flow](Mixer-and-Signal-Flow.md)** | How audio flows from samplers/synths through Insert FX chains to Master, `Cut Self`, solo rules, and automatic PDC. |

---

## Coming Next (Roadmap)

You are using **Phase 2: Plugins, Piano Roll & Workflow**. Here is what's planned next:
- **Phase 3 (Planned):** Song Playlist / Arrangement timeline, armed live audio recording, real-time STFT audio time-stretching, and offline WAV bounce.
