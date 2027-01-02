# Recording & Export

LeeOsDAW makes capturing live audio takes and bouncing release-ready WAV files fast, deterministic, and completely safe for real-time playback.

---

## 1. Live Audio Recording (`:arm` & `:rec`)

When you want to record a microphone, guitar, hardware synth, or external drum machine into your arrangement:

### Step-by-Step Workflow
1. **Arm a Mixer Insert (`:arm`):**
   Choose which mixer insert (`ins1`..`ins16`) will receive the incoming take:
   ```text
   :arm ins6
   ```
   *(To disarm later, run `:arm off` or `:arm 0`.)*
2. **Start Recording (`:rec [path]` or persistent `REC` button):**
   Click the persistent **`REC`** button in the Transport Bar (next to the `ARM:I<n>` / `ARM:--` badge) or run `:rec [path]`. If omitted, LeeOsDAW generates a timestamped `take_YYYYMMDD_HHMMSS.wav` file inside a `recordings/` directory (reporting a clear error if no insert is armed).
   Press **`Space`** to play along with your beat or Song arrangement while recording.
3. **Stop Recording & Auto-Import (`:rec`):**
   Run `:rec` again to stop. As soon as the background disk writer flushes and closes the WAV file, LeeOsDAW **automatically imports the recorded take onto your Playlist** as an Audio clip starting at the exact tick where you began recording—routed to your armed insert!

### How Lock-Free Recording Keeps Playback Glitch-Free

```mermaid
flowchart LR
    In["Hardware Audio Input<br/>(Mic / Line / Interface)"]:::in
    RT["AudioEngine::processBlock<br/>(Real-Time Audio Thread)"]:::rt
    Ring(["Pre-Allocated SPSC Ring Buffer<br/>65,536 Stereo Float Frames (~1.36 s @ 48 kHz)"]):::ring
    Disk["Background Disk Writer Thread<br/>(Drains Ring Buffer → .wav)"]:::disk
    PL["Playlist Auto-Import<br/>(New Audio Clip at Record Start Tick)"]:::pl

    In --> RT
    RT -->|"wait-free push (0 allocs)"| Ring
    Ring --> Disk
    Disk -.->|"on :rec stop"| PL

    classDef in fill:#ddf4ff,stroke:#0969da,color:#0550ae;
    classDef rt fill:#ffebe9,stroke:#cf222e,color:#a40e26;
    classDef ring fill:#fff8c5,stroke:#d4a72c,color:#24292f;
    classDef disk fill:#e6ffec,stroke:#1a7f37,color:#116329;
    classDef pl fill:#e0f7fa,stroke:#00838f,color:#006064;
```

- **Zero real-time disk I/O:** The audio thread never touches the filesystem or allocates memory; it only pushes stereo float frames into a pre-allocated wait-free SPSC ring buffer.
- **Overrun safety:** If the disk ever stalls under extreme system load, the recorder drops frames safely and increments an overrun counter rather than glitching your live playback.

---

## 2. Offline WAV Export (`:export`)

When your beat or Song arrangement is ready to share, master, or drop into another project, bounce it faster than real time using **`:export`**:

```text
:export [path] [32f | 16b]
:export! [32f | 16b]
```
Running `:export` without a path (or `:export!`) opens a non-blocking native OS Save WAV dialog while keeping playback undisturbed.

### Choosing Your Export Format

|      Format Flag      | Bit Depth & Encoding                    | Best Used For                                                                                                                                                                                                                         |
| :-------------------: | :-------------------------------------- | :------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| **`32f`** *(default)* | **32-bit IEEE Float WAV**               | Mastering, stems, archiving—preserves full floating-point dynamic range with zero quantization noise and no hard-clipping above `0 dBFS`.                                                                                             |
|       **`16b`**       | **16-bit Signed PCM WAV + TPDF Dither** | Final release, CD, streaming uploads, or portable players—applies deterministic Triangular Probability Density Function (**TPDF**) dithering before rounding to 16-bit PCM to eliminate harsh quantization distortion on quiet tails. |

### Examples
```text
# Bounce a 32-bit float master (default format)
:export my_track_32f.wav
:export my_track_32f.wav 32f

# Bounce a 16-bit TPDF-dithered release WAV
:export "my_track_16bit_master.wav" 16b
```

### What Gets Exported?
- **In `SONG` mode (`:mode song` / `Ctrl-t`):** Exports your entire Playlist from Bar 1 to the end of the last clip (including Pattern clips, STFT-stretched Audio clips, Automation ramps, parallel sends, sidechain ducking, and all Mixer FX).
- **In `PAT` mode (`:mode pat` / `Ctrl-t`):** Exports one full loop of your currently active Pattern.
- **Automatic PDC Tail Flush:** LeeOsDAW automatically appends your Mixer's total Master latency (`totalMasterLatencySamples`) to the render length so delayed FX tails and reverbs are never cut off early.
- **Isolated Render Pass:** Offline export runs on a background thread in a dedicated headless render pass in fixed `512`-sample blocks, so it never freezes the UI or disturbs your live playback state.
- **Progress Screen & Cancellation:** While exporting, a progress overlay displays the output filename, current phase (`Rendering audio...` / `Writing WAV file...`), progress bar, percentage, and rendered frame count. Press `Esc` or click **Cancel** to abort mid-render, remove any partial output file, and log the cancellation.

---

**Navigation:** [Wiki Home](Home.md) | [Getting Started](Getting-Started.md) | [Modes & Keybindings](Modes-and-Keybindings.md) | [Piano Roll](Piano-Roll.md) | [Playlist & Stretch](Playlist-and-Stretch.md) | [Plugins & Workflow](Plugins-and-Workflow.md) | [Ex Commands Reference](Ex-Commands-Reference.md) | [Mixer & Signal Flow](Mixer-and-Signal-Flow.md)

## Configurable Recordings & Export Directories

In `:paths` tab `3` (**Recordings & Export**), you can configure persistent custom defaults stored in `~/.config/LeeOsDAW/paths.json`:

- **Recordings Directory (`recordingsDir`)**: Used by `:rec` / Transport `REC` button when no explicit output path is given. Falls back to `<projectDir>/recordings` or `<tmp>/leeos_recordings` when unset.
- **Export Directory (`exportDir`)**: Used as the initial folder for the Save WAV dialog (`:export`) and for bare filenames (e.g., `:export mix.wav`). Explicit paths with directory separators remain unchanged.
