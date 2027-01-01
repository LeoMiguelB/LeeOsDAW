# Playlist & Stretch

Once you have a beat or melody you love, the **Multi-Pattern Bank**, **16-Track Song Playlist**, and **Signalsmith Stretch** real-time time-stretcher (MIT, multi-band phase-locked stereo coherence, crisp transient preservation, 0 ms read-ahead latency, zero RT heap allocations) let you arrange a full track—combining Pattern clips, time-stretched Audio clips, synced **`[AUDIO]` Channel Rack rows**, and Automation ramps without ever leaving the keyboard.

---

## 1. Multi-Pattern Bank (`:pat`) & Pattern vs. Song Mode (`Ctrl-t`)

LeeOsDAW supports up to **64 independent Patterns** (`Pattern 1` .. `Pattern 64`). Each pattern stores its own length (`1..64` steps), Channel Rack step grid, and 960 PPQN Piano Roll notes for every channel.

- **Switch, create, clone, rename, or delete patterns:**
  ```text
  :pat 1 "Main Groove"
  :pat 2 "Drum Fill"
  :patclone 1 "Groove B"     # Clone Pattern 1 into the first free slot and select it (undoable)
  :patrename 2 "Bridge Fill" # Rename Pattern 2 (omitting index renames the active pattern)
  :patdel 2                  # Tombstone Pattern 2 (keeps indices stable, removes its clips; refuses last pattern)
  ```
- **Switch between Pattern and Song playback:**
  - Starting playback from stopped (`Space` / `Ctrl+Space`) is **window-aware**: pressing Play while focused on the **Playlist** switches automatically to **`SONG`** mode; pressing Play while focused on **Channel Rack** or **Piano Roll** switches to **`PAT`** mode (preserving playhead position so post-cut `S` playback starts at the exact `sliceTick`). Press **`Ctrl-t`** or run `:mode song` / `:mode pat` to override explicitly (`Mixer`/`Browser` preserve the current mode).
  - **`PAT` mode:** Loops only the currently selected pattern—great for writing a new section.
  - **`SONG` mode:** Plays your entire **Playlist** timeline from Bar 1 across all 16 tracks. The Playlist playhead tracks absolute song time (`songTick % songLength`) instead of wrapping per pattern.

```mermaid
flowchart LR
    subgraph Bank["64-Pattern Bank (:pat 1..64)"]
        P1["Pattern 1<br/>Main Groove"]:::pat
        P2["Pattern 2<br/>Drum Fill"]:::pat
        P3["Pattern 3<br/>Chorus"]:::pat
    end

    subgraph Timeline["16-Track Song Playlist (ga / :playlist)"]
        T1["Track 1: Pattern Clips<br/>Pat 1 (Bars 1-3) • Pat 2 (Bar 4) • Pat 3 (Bars 5-8)"]:::pl
        T2["Track 2: Audio Clips<br/>Loop / Vocal (Optional 0 ms STFT Stretch)"]:::audio
        T3["Track 3: Automation Clips<br/>Mixer Gain &amp; Pan Ramps (:auto)"]:::auto
    end

    Mode{"Transport Mode<br/>(Ctrl-t / :mode)"}:::mode
    Engine["AudioEngine (960 PPQN)<br/>Lock-Free CompiledPlaylistPlan"]:::eng

    P1 --> T1
    P2 --> T1
    P3 --> T1
    Bank -->|"PAT Mode"| Mode
    Timeline -->|"SONG Mode"| Mode
    Mode --> Engine

    classDef pat fill:#ddf4ff,stroke:#0969da,color:#0550ae;
    classDef pl fill:#e0f7fa,stroke:#00838f,color:#006064;
    classDef audio fill:#e6ffec,stroke:#1a7f37,color:#116329;
    classDef auto fill:#fff8c5,stroke:#d4a72c,color:#24292f;
    classDef mode fill:#fbefff,stroke:#8250df,color:#512a97;
    classDef eng fill:#ffebe9,stroke:#cf222e,color:#a40e26;
```

---

## 2. Opening & Navigating the Playlist (`ga`)

Press **`ga`** in `NORMAL` mode (or run `:playlist`) to toggle and focus the docked **Playlist** pane. You can also jump to or from it with `Ctrl-w h/l/w` or by clicking inside the pane.

### Playlist `NORMAL` Mode Operators

| Key | Action | Count? |
| :--- | :--- | :---: |
| `h` / `l` | Move timeline cursor left / right by 1 Playlist snap (`1 bar` = `3840` ticks default) | Yes |
| `j` / `k` | Move track cursor down / up across Tracks `1..16` | Yes |
| `Enter` | Place (or remove) a **Pattern clip** of the active pattern at the cursor (uses active pattern length `lengthSteps * 240` ticks) | No |
| `x` | Delete clip **overlapping** cursor (works from anywhere inside a multi-bar clip) | No |
| `g<Space>` | **Seek & play** from the cursor bar/tick immediately | No |
| `gg` / `G` | Jump to top (Track 1) / bottom (Track 16, or `<count>G`) | Yes |
| Mouse wheel | `Wheel` vertical track scroll, `Shift+Wheel` horizontal bar scroll, `Ctrl+Wheel` horizontal zoom (`4` / `8` / `16` / `32` bars across all 16 tracks × 256 bars) | No |
| Ruler click | Click any bar on the top timeline ruler to seek the playhead immediately (`cmd::SetPlayheadTick`) | No |
| `m` | Toggle **Mute** on the clip at cursor | No |
| `S` (`Shift+s`) | **Slice** the clip under the cursor into two clips at the cursor tick (shows left-edge cut line, top notch caret, and `Cut @ Bar B.b (S)` header readout strictly inside a sliceable clip; advances Audio `sourceOffsetSamples` and recomputes windowed 64-bin waveforms) | No |
| `T` (`Shift+t`) | Toggle FL-style **Stretch Mode** (`[STRETCH]` header badge): switches `<`/`>` and mouse right-edge clip drag on Audio clips between trim (OFF) and pitch-preserving STFT stretch (ON) | No |
| `{` / `}` | Direct 1-key Audio clip **stretch** shorter / longer by Playlist snap regardless of `T` (auto-stamps `originalBpm` when unset; clamped to `[0.25x, 4.0x]`) | Yes |
| `<` / `>` | Shrink / extend clip duration by 1 Playlist snap (stretches Audio clips when `[STRETCH]` mode is ON) | Yes |
| `w` / `b` / `e` / `W` / `B` | Jump to next/prev clip start, clip end, or ±4-bar chunk (also works in `VISUAL` mode) | Yes |
| Mouse drag (right edge) | Trim clip (or pitch-preserving stretch Audio clip when `[STRETCH]` is ON), coalesced into a single undo transaction | No |
| `p` | Paste yanked Playlist clips at the cursor | Yes |
| `v` | Enter **`VISUAL`** mode to select a block of clips across tracks & bars | No |
| `gf` | Open the floating **Sample Picker** targeting the focused Playlist track & bar | No |
| Mouse drag (clip) | Move an existing clip across tracks & snapped bars (`4 px` threshold, grab-offset preserved, undoable) | No |
| Mouse drop (OS / Browser) | Drop supported audio files (`.wav`, `.aiff`, `.flac`, `.ogg`) onto any track & snapped bar (multi-file stacks tracks) | No |

### Playlist `VISUAL` Mode Operators

Press `v` in the Playlist to anchor a selection, expand it with `[count]h/l/j/k` (or `0`/`^`/`$`), then:
- **`[count]>` / `[count]<`** — **Prolong / shorten** all highlighted clips by `±count * playlistSnap` ticks (stays in `VISUAL` mode; undoable).
- **`y`** — **Yank (copy)** all clips in the selected track/bar region -> returns to `NORMAL` mode.
- **`d` or `x`** — **Delete** all clips in the selected region -> returns to `NORMAL` mode.
- Move to a new bar/track and press **`p`** (or **`3p`**) to paste!

> **Grid Snap:** Playlist snap defaults to **`bar`** (`3840` ticks) independently of the Piano Roll. Run `:snap pl <val>` (e.g. `:snap pl 1/2`) or press **`gs`** while the Playlist is focused to cycle snap resolutions.

---

## 3. The Three Clip Types

### A. Pattern Clips (`:clip pat`)
Triggers any pattern from your 64-pattern bank on the timeline.
```text
:clip pat <track 1..16> <bar 1..999> <patIdx 1..64> [bars 1..256]
```
Example:
```text
:clip pat 1 1 1 4     # Place Pattern 1 on Track 1, Bars 1–4
:clip pat 1 5 2 1     # Place Pattern 2 on Track 1, Bar 5
```

### B. Audio Clips (`:clip audio`, Drag-and-Drop & `gf`)
Places an audio file (WAV, AIFF, FLAC, OGG) directly onto a Playlist track and routes it to any mixer insert (`master` or `ins1..ins16`, defaulting to **`master` (`0`)** to match FL Studio).

```text
:clip audio <track 1..16> <bar 1..999> <path> [master | ins1..ins16]
```
Example:
```text
:clip audio 2 1 /path/to/breakbeat_128.wav
:clip audio 3 5 "/home/user/vocals/hook.wav" ins6
```

**Three interactive drop paths (all route to `Master` by default):**
1. **External OS drag-and-drop:** Drag one or more supported audio files from a GUI file manager directly onto the Playlist grid. A ghost preview snaps to the current Playlist grid, and multiple dropped files stack across consecutive tracks.
2. **Internal Browser drag-and-drop:** Drag an audio file from the docked **Browser** pane (`gb`) straight onto the Playlist grid (`4 px` drag threshold; clicking without dragging still activates the item).
3. **Context-aware Sample Picker (`gf` / `:pick`):** When the Playlist is focused, `gf`, `:pick`, and `:pick os` (`Ctrl-o`) target the Playlist cursor (`-> Playlist Trk N · Bar B`):
   - `Enter`: Drop clip at cursor & close
   - `Ctrl-Enter`: Drop clip, advance to next track, & stay open
   - `Shift-Enter`: Drop clip on next track & close

> **Async Decode & Waveforms:** Dropped and `:clip audio` clips insert an immediate placeholder (`[Loading...]`) and decode asynchronously off the UI thread while preserving `clipId`. Once decoded, the clip resizes to its true sample duration (unless manually resized) and renders a normalized 64-bin waveform in unclipped timeline coordinates (zooming in crops accurately rather than compressing the waveform). Overriding a synced `[AUDIO]` Channel Rack row with a new one-shot sample updates every linked Playlist Audio clip and recomputes its waveform automatically.

> **Linux Terminal File Managers:** Terminal file managers (`yazi`, `lf`, etc.) cannot emit X11 XDND file drops. Use `gf`, `Ctrl-v` clipboard paste, or `Ctrl-o` native OS file dialog instead.

```mermaid
flowchart LR
    OS["OS GUI File Manager<br/>(XDND / FileDragAndDropTarget)"] -->|"drop 1+ files"| PL["PlaylistPane<br/>(Snap Ghost + Track Stack)"]
    BR["BrowserPane (gb)<br/>(leeos_audio: drag)"] -->|"internal drag"| PL
    GF["Sample Picker (gf / Ctrl-o)<br/>(Playlist target)"] -->|"Enter / Ctrl-Enter / Shift-Enter"| PL
    PL -->|"cmd::AddAudioClip (Master 0)"| PS["ProjectState<br/>(Placeholder clipId)"]
    PS -->|"loadAudioClipAsync"| SL["SampleLoader<br/>(64-bin peaks + duration)"]
    SL -->|"pollSampleLoader"| PS
```

### C. Automation Clips (`:auto` and `:auto pan`)
Creates a smooth piecewise-linear ramp over a bar range to automate mixer strip gain (default) or stereo pan (`pan` prefix). Normalized values span `0.0` to `1.0` (`0.5` = center pan).
```text
:auto <track 1..16> <bar >=1> <bars 1..256> <ins1..ins16 | master> <startVal 0..1> <endVal 0..1>
:auto pan <track 1..16> <bar >=1> <bars 1..256> <ins1..ins16 | master> <startVal 0..1> <endVal 0..1>
```
Examples:
```text
:auto 4 1 2 ins5 0.0 1.0          # 2-bar gain fade-in on Insert 5 at Bar 1
:auto 4 17 4 master 1.0 0.0       # 4-bar Master gain fade-out starting at Bar 17
:auto pan 4 1 4 ins5 0.0 1.0      # 4-bar pan sweep left-to-right on Insert 5
```

---

## 4. Real-Time 0 ms STFT Stretch (`:stretch`)

Need to slow down a drum loop without lowering its pitch, shift a vocal up a fifth without speeding it up, or lock a 128 BPM sample to a 140 BPM project?

LeeOsDAW includes a built-in, zero-allocation **STFT phase-vocoder (`StftStretcher`)** that reads ahead in RAM so stretched Audio clips start with **0 ms effective latency** right on the beat!

```text
:stretch <clipId> <on | off> [ratio 0.25..4.0] [semitones -24..+24] [origBpm 0..999]
```

### Parameters Explained
- **`clipId`:** The 1-based ID of the Audio clip on your Playlist (the first clip created is `1`, second is `2`, etc.).
- **`on` / `off`:** Enables or bypasses STFT processing on that clip.
- **`ratio` (`0.25` .. `4.0`, default `1.0`):** Time-stretch factor.
  - `1.5` stretches the clip to 1.5x its original length (slower) while preserving pitch.
  - `0.5` compresses it to half its length (twice as fast) while preserving pitch.
- **`semitones` (`-24.0` .. `+24.0`, default `0.0`):** Independent pitch shift in semitones (`+12` = up 1 octave, `-5` = down a fourth).
- **`origBpm` (`0` .. `999`, default `0`):**
  - Set `0` to use your manual `ratio`.
  - Set a positive number (e.g., `128`) to **BPM-lock** the clip: LeeOsDAW automatically calculates the exact stretch ratio whenever you change `:bpm`!

### Practical Examples
```text
# 1. Half-time a vocal chop without changing its pitch
:stretch 2 on 2.0 0

# 2. Pitch a sample up +7 semitones (a perfect fifth) at original speed
:stretch 2 on 1.0 7

# 3. Lock a 128 BPM drum loop to whatever project tempo you set
:stretch 1 on 1.0 0 128
:bpm 140

# 4. Target the Audio clip under the Playlist cursor (omit clipId)
:cliproute ins5
:clipgain -3.5
:stretch on 1.25 2

# 5. Snap the Audio clip under the Playlist cursor to an exact bar count (0.125..256.0)
:fit 4
:fit 2.5
```

> **Interactive FL-Style Stretching & Multi-Loop Playback:** Pressing **`T`** toggles **`[STRETCH]`** mode (`>`/`<` and right-edge mouse drags stretch Audio clips with single-step undo coalescing), while **`[count]{`/`}`** and **`:fit <bars>`** always stretch regardless of `T`. Interactive stretching preserves `pitchSemitones`, scales `stretchRatio` multiplicatively clamped to **`[0.25x, 4.0x]`** (clamping duration to the achievable range), and auto-stamps `originalBpm` to the project BPM when unset so stretched clips stay tempo-locked across future `:bpm` edits. Resizing a clip to the rounded natural duration of its current source segment restores an exact `1.0x` ratio; any separate clip pitch offset remains active. Song-mode Audio clips (standard and STFT-stretched) loop cleanly across every `songTicks` boundary with zero RT heap allocations.

### Audio Clip Readout & Right-Click Menu
- Audio clip labels display `#<id> [M|I<n>]` and the Playlist header surfaces `#<id>`, routing (`M`/`I1..I16`), non-zero gain dB, and stretch status (`ST 1.25x +2.0st`) for the clip under the cursor.
- Right-click an Audio clip for a context menu with **Route to** (`Master` / `Insert 1..16`), **Gain** presets (`+6 dB` .. `-12 dB` / `0 dB Reset`), **Enable/Disable Stretch**, **Mute/Unmute**, and **Delete Clip**.

### Interactive Automation Curves & Breakpoint Editing
- Automation clips render piecewise-linear envelope curves and draggable breakpoint nodes.
- **Left-drag** a breakpoint to move it (time clamped to clip bounds, value `0.0..1.0`), coalesced into a single undo transaction.
- **Right-click** empty clip space to insert a breakpoint; **right-click** an interior breakpoint to delete it (endpoints remain protected).
- From the **MixerPane**, right-click any strip and pick **Create Automation Clip (Gain)** or **Create Automation Clip (Pan)** to insert a 4-bar flat clip initialized to that strip's current normalized value on the first open Playlist track (auto-opening the Playlist if hidden).

> **Under the Hood:** Whenever you edit the Playlist, LeeOsDAW compiles an immutable `CompiledPlaylistPlan` off the audio thread—pre-allocating every clip's `StftStretcher` buffers—and swaps it lock-free into `AudioEngine`. Live playback stays 100% glitch-free.

### Extended Zoom (`{1, 2, 4, 8, 16, 32}` Bars), Stopped-Only Slice Seek & Interactive Grab Mode
- **Zoom levels**: Playlist zooms horizontally across `{1, 2, 4, 8, 16, 32}` bars using `zi`/`zo`/`z0`/`zf`/`zz` or `Ctrl-=`/`Ctrl--`/`Ctrl-0`. At fine snaps (`1/32` and `none`), sub-bar grid lines render adaptively whenever pixel spacing is legible (`>= 6 px`), and mouse right-edge dragging respects fine snaps down to `15` ticks (`kNoneSnapMicroStepTicks`).
- **Stopped-only slice seek (`S`)**: slicing a clip while transport is stopped seeks the playhead directly to the cut tick so `Ctrl+Space` auditions immediately from the cut; slicing during active playback leaves the playhead undisturbed.
- **Interactive `PlaylistGrab` (`GRAB` mode)**: press `t` (Grab-Stretch Audio clip), `r` (Grab-Resize; `T` flips Trim ↔ Stretch live), or `M` (Grab-Move across tracks & timeline). Drive with Vim motions and `gs` mid-grab, then `Enter` to commit as 1 undo step or `Esc` to roll back cleanly. `:fit <bars>` remains available for exact numeric bar fitting.

> **Deferred FL-Parity Items:** The following are intentionally out of scope for the current pass and planned separately: sidechain routing into real CLAP/VST3/LV2 plugins, sample-accurate and plugin-parameter automation, swing/metronome/loop-region transport controls, and a per-step Graph Editor.

---

**Navigation:** [Wiki Home](Home.md) | [Getting Started](Getting-Started.md) | [Modes & Keybindings](Modes-and-Keybindings.md) | [Piano Roll](Piano-Roll.md) | [Plugins & Workflow](Plugins-and-Workflow.md) | [Recording & Export](Recording-and-Export.md) | [Ex Commands Reference](Ex-Commands-Reference.md) | [Mixer & Signal Flow](Mixer-and-Signal-Flow.md)
