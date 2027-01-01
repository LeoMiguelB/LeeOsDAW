# Plugins & Workflow

Phase 2 turns LeeOsDAW into a full production environment with **CLAP, VST3, and LV2 plugin hosting**, a **crash-isolated plugin scanner**, a **`/` Fuzzy Palette**, a **docked Sample & Plugin Browser**, **128-step Undo/Redo**, and **`.leeos` JSON Save/Load**.

---

## 1. Plugin Hosting (CLAP, VST3 & LV2)

LeeOsDAW hosts third-party plugins in two places:
- **Channel Instruments:** Replace a channel's sampler with any CLAP, VST3, or LV2 synthesizer or drum machine (`:plugin <ch> <query>`).
- **Mixer FX Chains:** Stack up to **8 serial effects** on any Mixer Insert (`ins1..ins16`) or on the `master` bus (`:fx <strip> <query>`).

### Crash-Isolated Scanning (`:scan`)

Third-party audio plugins can occasionally crash or hang when probed. To protect your session, LeeOsDAW never probes unknown binaries inside the DAW process—instead, it launches a standalone **`leeos_plugin_scanner`** subprocess one binary at a time:

```mermaid
flowchart LR
    DAW["LeeOsDAW (:scan [dir])"]:::daw -->|"spawns per binary"| Scanner["leeos_plugin_scanner<br/>(Isolated Subprocess, 10s timeout)"]:::scan
    Scanner -->|"valid JSON descriptor"| Cache["plugin_cache.json<br/>(Instant load next time)"]:::ok
    Scanner -->|"crash / non-zero / timeout"| Blacklist["plugin_blacklist.json<br/>(Skipped automatically)"]:::bad
    Cache --> Catalog["Plugin Catalog<br/>(Available in :plugin, :fx, Browser, /)"]:::cat

    classDef daw fill:#1a2634,stroke:#61afef,color:#e5e9f0;
    classDef scan fill:#2a241a,stroke:#e5c07b,color:#e5e9f0;
    classDef ok fill:#1f2a24,stroke:#98c379,color:#e5e9f0;
    classDef bad fill:#2c1e24,stroke:#e06c75,color:#e5e9f0;
    classDef cat fill:#241e30,stroke:#c678dd,color:#e5e9f0;
```

- Run `:scan` with no arguments to scan standard Linux locations:
  - `/usr/lib/clap` and `~/.clap`
  - `/usr/lib/vst3` and `~/.vst3`
  - `/usr/lib/lv2` and `~/.lv2`
- Or pass a custom folder: `:scan /path/to/plugins`.
- Valid plugins are cached in `~/.config/LeeOsDAW/plugin_cache.json`; crashing or hung binaries are recorded in `~/.config/LeeOsDAW/plugin_blacklist.json` so future scans stay fast and safe.

### Loading, Tweaking & Controlling Plugins

| Task | Command / Shortcut | Example |
| :--- | :--- | :--- |
| Load synth on channel | `a` (Rack), right-click → **Load Instrument Plugin...**, or `:plugin <ch> <query>` | `:plugin 5 Surge` |
| Append FX to mixer strip | Empty FX slot click, right-click → **Add FX Plugin...**, `a`/`Enter` (Mixer), or `:fx <insN\|master> <query>` | `:fx ins1 Compressor` |
| Bypass FX slot (`1..8`) | `:bypass <insN\|master> <slot>` | `:bypass ins1 1` |
| Remove FX slot (`1..8`) | `:rmfx <insN\|master> <slot>` | `:rmfx ins1 1` |
| Set parameter headlessly (`0.0..1.0`) | `:param <target> <slot> <nameOrIdx> <val>` | `:param 5 0 Cutoff 0.65` |
| Open native plugin GUI | `go` (in `NORMAL` mode) | Focus channel or mixer strip, press `go` |
| Attach / detach plugin GUI | `:editor <attach\|detach\|toggle>`, `Ctrl-Shift-d`, header **Detach/Attach** button, or `/` palette | `:editor toggle` |
| Set plugin sandbox mode | `:sandbox <per-plugin\|shared\|off>` | `:sandbox per-plugin` |
| Reload crashed/active plugin | `gr` or `:reload [target [slot]]` | `:reload ins1 1` |

> **Tip — Native CLAP/VST3/LV2 GUIs, Attached Overlay vs. Detached Mode & Focus:** Pressing **`go`** opens a plugin's native editor (including native `clap_plugin_gui_t` on X11/Win32) in a **worker-owned top-level window** (preserving 100% crash isolation with zero cross-process XEmbed). By default, editors open in **Attached (Overlay)** mode: centered over the DAW window, auto-recentering when the DAW moves/resizes (`SetEditorBounds` IPC), `alwaysOnTop`, and OS transient-parent hinted (`WM_TRANSIENT_FOR` on X11 / `GWLP_HWNDPARENT` on Windows) so tiling WMs float it centered above the DAW. Click **Detach**, press **`Ctrl-Shift-d`**, run **`:editor detach`**, or use the **`/`** palette to switch to a normal movable/tilable top-level window (**Detached** mode). Closing the window or pressing **`Ctrl-Esc`** sends `EditorClosed` IPC back to LeeOsDAW and restores keyboard focus in `NORMAL` mode. If the editor stays open, click a pane in the main DAW window to return keyboard focus to the workspace; enter **`PLAY`** mode and press a mapped note key to play the selected channel's instrument. Any failure opening an editor logs `ERROR [plugin]` to `leeosdaw.log` and displays in the Statusline.

### V2 Out-of-Process Live Plugin Sandboxing (`leeos_plugin_host`)

In addition to crash-isolated scanning (`:scan`), LeeOsDAW runs live CLAP, VST3, and LV2 plugins inside isolated **`leeos_plugin_host`** worker subprocesses by default:

```mermaid
flowchart LR
    subgraph DAW["LeeOsDAW Process"]
        AE["AudioEngine (RT Thread)"]:::daw
        OPN["OutOfProcessPluginNode<br/>(State Cache + Dynamic 2..18 ms Deadline)"]:::daw
        PSM["PluginSandboxManager<br/>(per-plugin / shared / off)"]:::daw
    end
    subgraph IPC["Cross-Platform Transport Seam"]
        SHM["Shared Memory + Futex<br/>(Win32: CreateFileMappingW / WaitOnAddress)"]:::ipc
        CTRL["Control Socket + Bounds/Attach/Errors<br/>(Win32: Named Pipe / WaitForSingleObject)"]:::ipc
    end
    subgraph Worker["leeos_plugin_host Subprocess"]
        WRT["Worker RT Audio Thread<br/>(SCHED_FIFO fallback SCHED_OTHER)"]:::work
        WUI["Attached/Detached Native Plugin GUI<br/>(CLAP/VST3/LV2, Ctrl-Shift-d / Ctrl-Esc)"]:::work
    end

    AE --> OPN
    PSM --> OPN
    OPN <--> SHM
    PSM <--> CTRL
    SHM <--> WRT
    CTRL <--> WUI
    CTRL -.->|"POLLHUP / waitpid"| PSM

    classDef daw fill:#1a2634,stroke:#61afef,color:#e5e9f0;
    classDef ipc fill:#241e30,stroke:#c678dd,color:#e5e9f0;
    classDef work fill:#2a241a,stroke:#e5c07b,color:#e5e9f0;
```

- **`per-plugin` (default):** One `leeos_plugin_host` process per plugin instance. A crashing or hung plugin outputs silence only on its own slot while every sibling plugin and the DAW keep playing.
- **`shared`:** One `leeos_plugin_host` process shared across all sandboxed plugins (lower RAM usage; a crash affects plugins inside that shared worker while keeping the DAW alive).
- **`off`:** Legacy in-process hosting (zero IPC overhead, useful for debugging; supports the same Attached/Detached header bar and `:editor` controls).
- **Dynamic RT deadline:** `OutOfProcessPluginNode` scales its live RT wait deadline automatically on `prepare(sampleRate, maxBlockSize)` via `clamp(0.75 * (maxBlockSize / sampleRate), 2 ms, 18 ms)` (`2 ms` at 128 samples, `8 ms` at 512 samples, `16 ms` at 1024 samples at 48 kHz) to prevent false `PluginWorkerTimeout` warnings at larger buffers.
- **Crash recovery:** Valid plugin state bytes are cached host-side on load, editor close, and `:w` save. Crashed slots display red **`CRASHED`** badges in the Channel Rack, `!` in the Mixer, and an alert in the Statusline. Press **`gr`** in `NORMAL` mode (or run **`:reload`**) to respawn a fresh worker from cached state.
- **Offline export determinism:** `:export` runs sandboxed plugins with a generous `500 ms` per-block deadline and fails explicitly instead of silently dropping frames if a worker crashes mid-bounce.

---

## 2. The `/` Selector Window (Fuzzy Palette, `PALETTE` Mode)

Press **`/`** from `NORMAL` mode (or **`a`** in Mixer/Channel Rack) to open the **Selector Window**—a keyboard-centric, subsequence-ranked launcher with a context title header, `Tab` filter tabs (`All`, `Effects`, `Instruments`, `Actions`), scrollable viewport (`Ctrl-j`/`Ctrl-k`/`Ctrl-d`/`Ctrl-u`/mouse wheel), right-aligned shortcut/format pills, footer keybind legend, and actionable empty-plugin guidance (`"No plugins found — run :paths or :scan! to add plugin folders"`).

> **Recursive Plugin Scanning (`:scan` / `:scan!`):** `PluginCatalog::scanDirectory()` recursively traverses nested vendor/category subdirectories while pruning `.vst3`/`.lv2` bundles (probing each bundle once without descending into `Contents/`), guarding against symlink directory cycles, and skipping hidden dot-subdirectories while still permitting hidden scan roots (`~/.vst3`, `~/.clap`, `~/.lv2`).

The palette indexes **four unified categories** at once:
1. **Actions:** Transport, panes, undo/redo, and common workflow commands.
2. **Plugins:** Every scanned CLAP, VST3, and LV2 instrument or effect.
3. **Parameters:** Live parameters on the focused channel's instrument or focused mixer strip's FX chain.
4. **Samples:** Audio files indexed from your Browser directories.

**Controls:**
- Type any characters (e.g., `cut`, `comp`, `808`) to filter results instantly.
- Press **`Backspace`** to edit the query.
- Press **`Enter`** to execute the top/selected match and return to `NORMAL`.
- Press **`Esc`** to close without executing.

---

## 3. Docked Sample & Plugin Browser (`gb` / `:browser`)

Press **`gb`** in `NORMAL` mode—or run `:browser` (optionally `:browser "/path/to/samples"`)—to toggle the docked **Browser** pane on the left side of the workspace.

- Navigate the Browser list with **`j` / `k`** (counts like `5j` work too).
- Switch focus away from or back to the Browser using **`Ctrl-w h/l/w`** or by clicking any pane.
- Close the Browser anytime with **`gb`** or `:browser` to reclaim screen space.

---

## 4. Undo & Redo (`u` / `Ctrl-r`)

LeeOsDAW keeps a **128-step Undo/Redo history** of every structural and musical edit:
- Step toggles, clears, visual deletes, and pastes
- Piano Roll note inserts, deletes, resizes, velocity nudges, Slide toggles, transposes, and quantizes
- Channel additions, sample loads, Cut Self toggles, and mixer routing changes
- Mixer fader, pan, mute, and solo changes
- Plugin loads, FX removals, bypass toggles, and parameter edits

**Shortcuts (in `NORMAL` mode):**
- **`u`** — Undo the last edit.
- **`Ctrl-r`** — Redo an undone edit.

*(Transport play/stop and cursor movement are never pushed to the undo stack, so pressing `u` always undoes an actual musical or mixing change—and swaps audio state lock-free without glitching playback.)*

---

## 5. Saving & Loading Projects (`:w` / `:e`)

LeeOsDAW saves projects as human-readable, versioned **`.leeos` JSON files** (`schemaVersion: 1`).

### What Gets Saved
- Project tempo (`bpm`) and pattern length (`patternLength`)
- All channels: names, sample paths, step masks, full 960 PPQN Piano Roll notes (including velocity and Slide flags), gain, pan, mute, solo, `Cut Self`, target mixer insert, and instrument plugin state (base64-encoded binary state blob)
- All 17 mixer nodes (`Master` + `ins1..ins16`): gain, pan, mute, solo, and every ordered FX slot (plugin descriptor, bypass state, and base64-encoded state blob)
- All custom mixer submix routing edges (`mixerEdges`)

### Commands
```text
:w my_song.leeos        # Save project to my_song.leeos
:w                      # Quick-save to the current project file
:save my_song.leeos     # Alias for :w

:e my_song.leeos        # Load project from my_song.leeos
:open my_song.leeos     # Alias for :e
```

> **Graceful Missing-Asset Handling:** If you move a project to another machine and a sample or plugin binary isn't installed there, `:e` still loads the rest of your beat, Piano Roll notes, and mixer routing cleanly and shows a warning in the statusline telling you what was missing.

---

## 6. Diagnostics, Logs & Crash Reports

LeeOsDAW includes a 3-layer, real-time-safe diagnostic logging system that records session activity and crashes without ever allocating memory or locking on the audio thread:

- **`~/.local/share/LeeOsDAW/logs/leeosdaw.log`** (rotated across 5 sessions: `leeosdaw.log`, `leeosdaw.1.log`..`leeosdaw.4.log`): Records app startup, audio/MIDI device status, plugin scans/blacklists/loads/editor errors (`[plugin]`), executed Ex commands (`INFO [cmd]`) and parse errors (`WARN [cmd]`), channel/Piano Roll clear edits (`INFO [edit]`), project save/load, recording, export, and RT diagnostic events drained at 30 Hz from a wait-free SPSC ring buffer.
- **`~/.local/share/LeeOsDAW/logs/crash.log`**: Written by an async-signal-safe POSIX signal handler (`SIGSEGV`, `SIGABRT`, `SIGBUS`, `SIGFPE`, `SIGILL`) capturing symbolicated stack traces via `-rdynamic` without touching the heap.

```mermaid
flowchart LR
    UI["UI / Non-RT Threads<br/>(App, Audio Device, Plugins, Project, Export)"]:::ui -->|"direct formatted write"| LogFile["leeosdaw.log<br/>(Rotated x5 sessions)"]:::ok
    RT["RT Audio Thread<br/>(processBlock)"]:::rt -->|"pushRtEvent (wait-free, no alloc)"| Ring["Wait-Free SPSC Ring Buffer"]:::ring
    Ring -->|"drainRtEvents (30 Hz timer)"| LogFile
    Sig["POSIX Signal Handler<br/>(SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL)"]:::bad -->|"symbolicated backtrace (-rdynamic)"| CrashLog["crash.log"]:::bad

    classDef ui fill:#1a2634,stroke:#61afef,color:#e5e9f0;
    classDef rt fill:#2a241a,stroke:#e5c07b,color:#e5e9f0;
    classDef ring fill:#241e30,stroke:#c678dd,color:#e5e9f0;
    classDef ok fill:#1f2a24,stroke:#98c379,color:#e5e9f0;
    classDef bad fill:#2c1e24,stroke:#e06c75,color:#e5e9f0;
```

### Quick Troubleshooting

```bash
tail -n 50 ~/.local/share/LeeOsDAW/logs/leeosdaw.log
cat ~/.local/share/LeeOsDAW/logs/crash.log
```

---

**Navigation:** [Wiki Home](Home.md) | [Getting Started](Getting-Started.md) | [Modes & Keybindings](Modes-and-Keybindings.md) | [Piano Roll](Piano-Roll.md) | [Ex Commands Reference](Ex-Commands-Reference.md) | [Mixer & Signal Flow](Mixer-and-Signal-Flow.md)

## Persistent Plugin Paths & Blacklist Clearing

LeeOsDAW stores plugin search paths in `~/.config/LeeOsDAW/paths.json` (merging built-in OS defaults marked `isDefault: true` with user custom paths).

- Running `:scan` with no arguments scans **all enabled** default and custom paths (skipping disabled defaults).
- Running `:scan <dir>` auto-saves `<dir>` as an enabled custom path and scans it immediately.
- Running `:scan!` opens the Unified Directory Picker (with `Ctrl-o` OS fallback) to choose, save, and scan a folder.
- Open `:paths` (tab 1) and press `B` to inspect quarantined plugins and press `c`/`Enter` to clear the blacklist (`PluginCatalog::clearBlacklist()`).
