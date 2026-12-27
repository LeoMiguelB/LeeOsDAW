# Welcome to the LeeOsDAW Wiki

LeeOsDAW is a beat-making and mixing DAW designed for **flow**. Whether you live on the keyboard or love clicking in drum patterns with a mouse, LeeOsDAW keeps everything visible in one docked workspace with zero nested menus.

---

## The Core Mental Model

If you understand four simple ideas, you already understand LeeOsDAW:

1. **Channel Rack + Mixer (FL-style):**
   - Your **Channel Rack** (left pane) holds up to 32 sample channels (`Kick`, `Snare`, `Hat`, `808`, ...) and a 16th-note step grid (`1..64` steps).
   - Each channel sends its audio into a **Mixer Insert** (`I1`..`I16`) or directly to the **Master** bus (`M`). Inserts can even route into *other* inserts to build drum buses or submixes.
2. **Modal Editing (Vim-style):**
   - Just like Vim, the keyboard changes role depending on your current mode (`NORMAL`, `INSERT`, `PLAY`, `VISUAL`, `COMMAND`).
   - Lost? Hit **`Esc`** at any time. It always brings you safely back to `NORMAL` mode and stops any stuck QWERTY notes.
3. **Always-Live MIDI:**
   - Plug in a USB/MIDI controller and play notes immediately—in *any* mode. Incoming MIDI always plays the channel currently highlighted by your cursor in the Channel Rack.
4. **Full Mouse Parity:**
   - Every essential control works with the mouse too: click steps to toggle them, click `M`/`S`/`C` buttons, drag mixer faders vertically, or drag the BPM box up and down. Clicking a pane automatically syncs your keyboard cursor there.

---

## Workspace Layout

```mermaid
flowchart TB
    subgraph Window["LeeOsDAW Single-Window Docked Workspace"]
        Transport["Transport Bar (Top 40 px)<br/>Play/Stop • BPM (- / + / drag) • Bar:Beat:Step • CPU %"]:::bar

        subgraph MainArea["Center Split (Ctrl-w h / l / w)"]
            direction LR
            Rack["Channel Rack (Left 52%)<br/>Up to 32 Channels • Target Insert (M / I1..I16)<br/>Mute (M) • Solo (S) • Cut Self (C)<br/>16th-Note Step Grid (1..64 Steps)"]:::rack
            Mixer["Mixer Pane (Right 48%)<br/>Master (M) + Inserts 1..16<br/>Stereo L/R Peak Meters • Faders (-60..+6 dB)<br/>Mute / Solo • Pan Bars"]:::mixer
            Rack -->|"channel audio"| Mixer
        end

        Status["Statusline Bar (Bottom 28 px)<br/>Mode Badge • Focused Pane • Cursor Coords • Count / :Command • Audio & MIDI Status"]:::bar
    end

    Transport --- Rack
    Transport --- Mixer
    Rack --- Status
    Mixer --- Status

    classDef bar fill:#1e222a,stroke:#5c6370,color:#e5e9f0;
    classDef rack fill:#1a2634,stroke:#61afef,color:#e5e9f0;
    classDef mixer fill:#241e30,stroke:#c678dd,color:#e5e9f0;
```

### What Each Area Shows
- **Transport Bar (top):** Play/Stop button, `-`/`+` and vertically draggable `BPM` readout, current `Bar:Beat:Step` position, and real-time audio `CPU %`.
- **Channel Rack (left):** Channel number (`1..32`), name, target mixer insert (`M` or `I1`–`I16`), `M`ute / `S`olo / `C`ut-Self toggles, and step buttons grouped in 4-step beats.
- **Mixer (right):** Master strip (`M`) plus 16 Insert strips (`1`–`16`), each with stereo L/R peak meters, a fader (`-60 dB` to `+6 dB`), `M`ute / `S`olo buttons, and a stereo Pan bar.
- **Statusline (bottom):** Color-coded current mode badge, focused pane, exact cursor coordinate (`CH 1 : ST 1`, `INS 1`, or `MASTER`), pending count or `:command` input, status/error messages, and Audio/MIDI device status.

---

## Wiki Table of Contents

| Guide | What You'll Learn |
| :--- | :--- |
| **[Getting Started](Getting-Started.md)** | Build & run LeeOsDAW, then make your first beat in 60 seconds. |
| **[Modes & Keybindings](Modes-and-Keybindings.md)** | All 5 modes, `Ctrl-w` pane navigation, counts, visual copy/paste, and the 2-row QWERTY piano. |
| **[Ex Commands Reference](Ex-Commands-Reference.md)** | Full reference for `:bpm`, `:steps`, `:add`, `:load`, `:route`, `:vol`, `:pan`, `:cutself`, and `:q`. |
| **[Mixer & Signal Flow](Mixer-and-Signal-Flow.md)** | How audio flows from channels to Master, why `Cut Self` matters, submixes, solo rules, and PDC. |

---

## Coming Next (Roadmap)

You are using **Phase 1: Playable Beat Core**. Here is what's on the horizon so you know what's built today vs. what's coming later:
- **Phase 2 (Next):** CLAP & VST3 plugin hosting on mixer inserts, a full Piano Roll for melodic patterns, and project save/load.
- **Phase 3 (Planned):** Song Playlist / Arrangement timeline and real-time audio stretching.
