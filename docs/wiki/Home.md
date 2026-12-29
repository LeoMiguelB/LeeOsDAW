# Welcome to the LeeOsDAW Wiki

LeeOsDAW is a beat-making, melody-writing, arranging, recording, and mixing DAW designed for **flow**. Whether you live on the keyboard or love clicking in patterns, melodies, and song clips with a mouse, LeeOsDAW keeps everything visible in one docked workspace with zero nested menus.

---

## The Core Mental Model

If you understand six simple ideas, you already understand LeeOsDAW:

1. **Channel Rack + Piano Roll + Multi-Pattern Bank (FL-style):**
   - Your **Channel Rack** holds up to 32 channels (`Kick`, `Snare`, `Hat`, `808`, synths, ...), each powered by either a built-in **polyphonic sample player** or a **CLAP / VST3 / LV2 instrument plugin**.
   - Program drums quickly on the 16th-note **Step Grid** (`1..64` steps), or press **`gp`** to open the **960 PPQN Piano Roll** for chords, melodies, and FL-style **Slide** notes.
   - Switch between up to **64 independent Patterns** (`:pat 1`, `:pat 2 "Chorus"`, ...) to build verses, choruses, fills, and drum breaks.
2. **Song Playlist & Real-Time Stretch:**
   - Press **`ga`** to open the docked **16-track Playlist** and arrange **Pattern clips**, **Audio clips** (with optional 0 ms real-time STFT time-stretching & pitch-shifting via `:stretch`), and **Automation clips** (`:auto`).
   - Press **`Ctrl-t`** (or `:mode song` / `:mode pat`) at any time to flip between looping your active **Pattern** and playing your full **Song** arrangement.
3. **Flexible DAG Mixer (FX Chains, Sends, Sidechain & PDC):**
   - Each channel routes into a **Mixer Insert** (`I1`..`I16`) or directly to the **Master** bus (`M`). Every insert (and Master) holds up to **8 FX plugin slots**.
   - Build submix buses (`:route`), **pre-fader / post-fader parallel sends** (`:send`), and **zero-bleed sidechain** routes (`:sidechain`)—all with automatic sample-accurate Plugin Delay Compensation (PDC) and cycle protection.
4. **Live Recording & Offline WAV Export:**
   - Arm any mixer insert (`:arm ins1`), hit `:rec` to capture live audio through a lock-free ring buffer (automatically imported onto your Playlist as an Audio clip), and bounce your finished track with `:export` in **32-bit float** or **16-bit TPDF-dithered** WAV.
5. **Modal Editing (Vim-style) + Instant Search:**
   - Just like Vim, the keyboard changes role depending on your current mode (`NORMAL`, `INSERT`, `PLAY`, `VISUAL`, `COMMAND`, `PALETTE`).
   - Lost? Hit **`Esc`** at any time. It always brings you safely back to `NORMAL` mode, closes overlays, and stops any stuck QWERTY notes.
   - Press **`/`** for the **Fuzzy Palette**, **`u` / `Ctrl-r`** for **128-step Undo/Redo**, and `:w` / `:e` for human-readable **`.leeos` JSON** Save/Load.
6. **Always-Live MIDI & Full Mouse Parity:**
   - Plug in a USB/MIDI controller and play notes immediately—in *any* mode.
   - Every essential control works with the mouse too: click steps, notes, or Playlist clips, drag faders, click `M`/`S`/`C` buttons, or drag the BPM readout up and down. Clicking any pane automatically syncs your keyboard focus and cursor there.

---

## Workspace Layout

```mermaid
flowchart TB
    subgraph Window["LeeOsDAW Single-Window Docked Workspace"]
        Transport["Transport Bar (Top)<br/>Play/Stop • PAT / SONG Mode (Ctrl-t) • Active Pattern • BPM • Bar:Beat:Step • REC • CPU %"]:::bar

        subgraph MainArea["Docked Panes (Ctrl-w h / j / k / l / w)"]
            direction LR
            Browser["Browser Pane (gb / :browser)<br/>Samples &amp; Scanned Plugins"]:::browser
            subgraph Center["Sequencer &amp; Arrangement Stack"]
                direction TB
                Rack["Channel Rack (Up to 32 Channels • 64 Patterns)<br/>Sample or Instrument Plugin • Target Insert (M / I1..I16)<br/>Mute (M) • Solo (S) • Cut Self (C) • Step Grid (1..64)"]:::rack
                PianoRoll["Piano Roll Pane (gp / :pr)<br/>960 PPQN Grid • Velocity • FL-Style Slide Notes<br/>Transpose &amp; Quantize"]:::pr
                Playlist["Playlist Pane (ga / :playlist)<br/>16 Arrangement Tracks • Pattern, Audio (Waveforms + STFT Stretch) &amp; Automation Clips<br/>OS/Browser Drop • Drag-to-Move • Slice (S) • Mute (m) • Resize (&lt;/&gt;) • Visual Yank/Paste"]:::playlist
                Rack -.->|"per-channel notes"| PianoRoll
                Rack -.->|"pattern clips"| Playlist
            end
            Mixer["Mixer Pane (Right)<br/>Master (M) + Inserts 1..16<br/>8 FX Slots • Pre/Post Sends &amp; Sidechain • Armed Rec<br/>Stereo Peak Meters • Faders (-60..+6 dB) • Mute / Solo • Pan"]:::mixer
            Browser -.->|"load sample / plugin"| Rack
            Rack -->|"channel audio"| Mixer
            Playlist -->|"audio clips &amp; automation"| Mixer
        end

        Overlay["Floating Overlays<br/>Sample Picker (gf / :pick) • Fuzzy Palette (/) • Pop-Out Plugin GUI (go)"]:::overlay
        Status["Statusline Bar (Bottom)<br/>Mode Badge • Focused Pane • Cursor Coords • Count / :Command • Audio &amp; MIDI Status"]:::bar
    end

    Transport --- MainArea
    MainArea --- Overlay
    Overlay --- Status

    classDef bar fill:#1e222a,stroke:#5c6370,color:#e5e9f0;
    classDef browser fill:#1f2a24,stroke:#98c379,color:#e5e9f0;
    classDef rack fill:#1a2634,stroke:#61afef,color:#e5e9f0;
    classDef pr fill:#2a241a,stroke:#e5c07b,color:#e5e9f0;
    classDef playlist fill:#1b2b2b,stroke:#56b6c2,color:#e5e9f0;
    classDef mixer fill:#241e30,stroke:#c678dd,color:#e5e9f0;
    classDef overlay fill:#2c1e24,stroke:#e06c75,color:#e5e9f0;
```

### What Each Area Shows
- **Transport Bar (top):** Play/Stop button, `PAT`/`SONG` mode indicator (`Ctrl-t`), active Pattern readout, `-`/`+` and vertically draggable `BPM`, current `Bar:Beat:Step` position, recording status, and real-time audio `CPU %`.
- **Browser (optional left dock, `gb`):** Browse local sample directories and scanned CLAP/VST3/LV2 plugins without leaving the workspace.
- **Channel Rack (center-top):** Channel number (`1..32`), name, sample or hosted instrument plugin, target mixer insert (`M` or `I1`–`I16`), `M`ute / `S`olo / `C`ut-Self toggles, and step buttons grouped in 4-step beats for the active Pattern.
- **Piano Roll (optional center-middle dock, `gp`):** Full 960 PPQN melodic editor for the currently focused channel and active Pattern, supporting chords, velocity, and FL-style Slide notes.
- **Playlist (optional center-bottom dock, `ga`):** 16-track Song timeline holding Pattern clips, Audio clips (with optional STFT time-stretch/pitch-shift), and Automation clips.
- **Mixer (right):** Master strip (`M`) plus 16 Insert strips (`1`–`16`), each with up to 8 FX slots, parallel pre/post sends, sidechain routing, record-arming, stereo L/R peak meters, fader (`-60 dB` to `+6 dB`), `M`ute / `S`olo buttons, and stereo Pan bar.
- **Statusline (bottom):** Color-coded mode badge (`NORMAL`, `INSERT`, `PLAY`, `VISUAL`, `COMMAND`, `PALETTE`), focused pane, exact cursor coordinate, pending count or `:command` input, status/error messages, and Audio/MIDI device status.

---

## Wiki Table of Contents

| Guide | What You'll Learn |
| :--- | :--- |
| **[Getting Started](Getting-Started.md)** | Build & run LeeOsDAW, then make your first beat, Song arrangement, and WAV bounce in 60 seconds. |
| **[Modes & Keybindings](Modes-and-Keybindings.md)** | All 7 modes (including `PICKER` floating Sample Picker), clipboard paste (`Ctrl-v`/`Ctrl-u`/`Ctrl-w`), `Space`/`Ctrl+Space` transport, `Ctrl-w` navigation & pane resizing (`<>+-=`), `0`/`^`/`$`, `gs`/`gv`/`R`/`gf`, Playlist & Piano Roll operators, visual bulk resize, and the 2-row QWERTY piano. |
| **[Piano Roll](Piano-Roll.md)** | 960 PPQN note entry, resizing, velocity nudging, visual transpose/quantize, and FL-style Slide portamento. |
| **[Playlist & Stretch](Playlist-and-Stretch.md)** | 64-pattern bank, Pattern vs. Song mode, OS/Browser drag-and-drop & `gf` Audio clips (async 64-bin waveforms, `Master` default), clip mouse drag-to-move, Vim editing, and real-time 0 ms STFT time-stretching & pitch-shifting. |
| **[Plugins & Workflow](Plugins-and-Workflow.md)** | Crash-isolated plugin scanning, V2 out-of-process plugin sandboxing (`:sandbox`, `:reload`, `gr`), worker-owned floating GUIs, CLAP/VST3/LV2 instruments & FX, `/` Fuzzy Palette, Browser, Undo/Redo, `.leeos` Save/Load, and Diagnostics & Crash Logs. |
| **[Recording & Export](Recording-and-Export.md)** | Live audio input arming (`:arm`), lock-free recording (`:rec`) with automatic Playlist import, and offline 32-bit float / 16-bit TPDF-dithered WAV bounce (`:export`). |
| **[Ex Commands Reference](Ex-Commands-Reference.md)** | Complete reference for all `:` commands (including `:pick`, `:load!`, `:roots`, `:snap`, `:rename`, `:stepview`, `:fill`, `:clearpr`, `:pitch`, `:patclone`, `:patdel`, `:patrename`, `:auto pan`), syntax, ranges, and copy-pasteable examples. |
| **[Mixer & Signal Flow](Mixer-and-Signal-Flow.md)** | How audio flows from samplers/synths and Playlist clips through Insert FX chains, Pre/Post parallel sends, and zero-bleed Sidechain to Master with automatic PDC. |
