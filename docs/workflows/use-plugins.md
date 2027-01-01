---
title: Use & Recover Plugins
description: Scan CLAP/VST3/LV2 plugins safely, insert instruments and mixer FX, tweak parameters headlessly, open floating GUIs, and recover crashed sandboxed plugins.
keywords: [plugin, plugins, insert plugin, scan, clap, vst3, lv2, decent sampler, synth, instrument, fx, effect, bypass, rmfx, remove fx, param, knob, gui, editor, window, go, sandbox, isolate, per-plugin, shared, crash, recover, reload, gr, logs]
---

# Use & Recover Plugins

Host **CLAP, VST3, and LV2** instruments (in the Channel Rack) and effects (up to **8 FX slots** per Mixer insert and Master). Live plugins run out-of-process by default so a buggy plugin never crashes LeeOsDAW.

## Quick Path

| Task | Where | Keys / Command |
| :--- | :--- | :--- |
| Scan system plugins once | Anywhere (`COMMAND`) | `:scan [dir]` |
| Insert a plugin quickly | Anywhere / Mixer / Rack | `/` (all), Mixer empty FX click / right-click **Add FX Plugin...** / `a` / `Enter` (**Effects** only with `CLAP`/`VST3`/`LV2` badges), Rack `a` / right-click **Load Instrument Plugin...** (**Instruments** only) |
| Load instrument on a channel | Anywhere (`COMMAND`) | `:plugin <ch> <query>` |
| Rename channel after loading | Channel Rack (`NORMAL`) | `R` or `:rename [ch] <name>` |
| Append FX to a mixer strip | Anywhere (`COMMAND`) | `:fx <insN\|master> <query>` |
| Bypass / remove FX slot | Anywhere (`COMMAND`) | `:bypass <strip> <1..8>` / `:rmfx <strip> <1..8>` |
| Tweak a parameter headlessly | Anywhere (`COMMAND`) | `:param <target> <slot> <nameOrIdx> <0..1>` |
| Open native plugin GUI | Rack or Mixer (`NORMAL`) | `go` (`Ctrl-Esc` closes; `Ctrl-Shift-d` toggles Attached ↔ Detached) |
| Attach / detach plugin GUI | Anywhere (`COMMAND`) / Palette | `:editor <attach\|detach\|toggle>` or `/` → **Plugin Editor: Detach/Attach** |
| Set isolation mode | Anywhere (`COMMAND`) | `:sandbox <per-plugin\|shared\|off>` |
| Reload crashed/active plugin | Rack or Mixer (`NORMAL`) | `gr` or `:reload [target [slot]]` |

---

## Steps

### 1. Scan plugins (crash-isolated)
```text
:scan
```
Or pass a custom folder: `:scan /opt/my-plugins/clap`.
- Runs each binary inside a separate `leeos_plugin_scanner` subprocess (10s timeout).
- Valid plugins are cached in `~/.config/LeeOsDAW/plugin_cache.json`.
- Crashing/hung binaries are quarantined in `plugin_blacklist.json`.

### 2. Insert an instrument or FX plugin
There is no single-key shortcut that directly inserts a plugin—use either **`/`** or an Ex command:
- **Fastest (Selector Window / Fuzzy Palette):** Press **`/`** in `NORMAL` mode (or **`a`** in Mixer/Channel Rack), use `Tab` to switch between `All`/`Effects`/`Instruments`/`Actions`, scroll with `Ctrl-j`/`Ctrl-k`/`Ctrl-d`/`Ctrl-u`, type part of the plugin name (e.g., `decent` or `comp`), and press **`Enter`**.
- **Recursive Scanning:** `:scan` / `:scan!` recursively discovers `.clap`, `.vst3`, and `.lv2` plugins across nested vendor/category subdirectories while pruning `.vst3`/`.lv2` bundle internals, guarding against symlink cycles, and skipping hidden dot-subdirectories (while still scanning hidden roots like `~/.vst3`, `~/.clap`, `~/.lv2`).
- **Instrument on a channel:**
  ```text
  :add "Decent Sampler"
  :plugin 5 "Decent Sampler"
  ```
  If you loaded it onto an existing channel, focus that row and press **`R`** (`Shift+r`) to rename it.
- **Effect on a mixer strip (slots `1..8`):**
  ```text
  :fx ins1 Compressor
  :fx master Limiter
  ```

### 3. Open the GUI or tweak parameters headlessly
- **Open native GUI (CLAP, VST3, LV2):** Focus the channel or mixer strip and press **`go`**. By default, editors open in **Attached (Overlay)** mode — centered over the DAW with `alwaysOnTop` and OS transient-parent hints (`WM_TRANSIENT_FOR` on X11, `GWLP_HWNDPARENT` on Windows), automatically re-centering as you move or resize LeeOsDAW.
- **Return keyboard focus while editor stays open:** Click a pane in the main DAW window. The editor remains open; enter **`PLAY`** mode with **`Ctrl-t`** or **`P`**, then press a mapped note key to play the selected channel's plugin.
- **Detach / re-attach:** Click **Detach / Attach** in the editor header bar, press **`Ctrl-Shift-d`**, run **`:editor <attach|detach|toggle>`**, or use the **`/`** palette. Close the window or press **`Ctrl-Esc`** to return focus to `NORMAL` mode.
- **No GUI needed (`:param`):** Use `slot = 0` for a channel instrument, or `1..8` for a mixer FX slot:
  ```text
  :param 5 0 Cutoff 0.65
  :param ins1 1 Threshold 0.4
  :param master 1 "Output Gain" 0.8
  ```
- **Bypass / remove FX:**
  ```text
  :bypass ins1 1
  :rmfx ins1 2
  ```

### 4. Recover a crashed sandboxed plugin
Live plugins run in isolated `leeos_plugin_host` workers (`:sandbox per-plugin` by default; also `shared` or `off`) with a buffer-scaled RT audio deadline (`clamp(0.75 * blockDuration, 2 ms, 18 ms)` live; `500 ms` offline export).
- If a plugin crashes, only that slot outputs silence and shows a red **`CRASHED`** badge (Channel Rack) or `!` (Mixer).
- Focus the slot and press **`gr`** (or run `:reload` / `:reload ins1 1`) to respawn a fresh worker from its last cached state.

---

## Tips
- **Logs for troubleshooting:** `~/.local/share/LeeOsDAW/logs/leeosdaw.log` (including `ERROR [plugin]` entries if a plugin editor fails to open) and `crash.log`.
- **Change sandbox policy:** `:sandbox shared` reduces RAM; `:sandbox off` runs in-process (only applies to newly loaded plugins).

## Related
- [Mix, Route & Sidechain](mix-and-route.md)
- [Navigate & Manage Workspace](navigate-and-customize.md)
- [Plugins & Workflow Deep Reference](../wiki/Plugins-and-Workflow.md)

## Configure Custom Plugin Search Paths

- Run `:pluginpaths add <dir>` or `:scan <dir>` to persist a custom plugin directory in `~/.config/LeeOsDAW/paths.json`.
- Run `:scan!` to choose, save, and scan a directory using the Unified Directory Picker (`Ctrl-o` for OS dialog).
- Run `:scan` with no arguments to scan all enabled default and custom paths.
- Press `B` on tab `1` of `:paths` to inspect quarantined plugins and press `c`/`Enter` to clear the blacklist.
