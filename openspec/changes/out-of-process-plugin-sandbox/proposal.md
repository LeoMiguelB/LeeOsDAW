# Proposal

## Why

In V1, live third-party CLAP, VST3, and LV2 plugins load directly into the LeeOsDAW process via `dlopen()`. While `:scan` already isolates crashes in `leeos_plugin_scanner`, any runtime `SIGSEGV`, `SIGABRT`, or hang inside a hosted plugin's DSP or GUI (such as the DecentSampler `1.23.5` update-dialog `SIGSEGV`) terminates the entire DAW process and risks losing active session work. Introducing out-of-process live plugin sandboxing for V2 gives LeeOsDAW Bitwig/REAPER-grade crash survival while keeping real-time latency low, Linux-first execution fast, and Windows portability clean behind a single OS transport seam.

## What Changes

- Add an isolated plugin host worker executable (`leeos_plugin_host`) that reuses `ClapPluginHost` and `JucePluginHost` outside the main LeeOsDAW process.
- Introduce a cross-platform `IPluginHostTransport` seam with a POSIX implementation (`memfd_create` + `mmap` shared memory, bounded-deadline Linux `futex` real-time sync, `AF_UNIX` `SOCK_SEQPACKET` control/crash detection, and worker `SCHED_FIFO` audio priority) and a documented 1-to-1 Win32 drop-in mapping (`CreateFileMappingW`, `WaitOnAddress`, Named Pipes, `CreateProcessW`, `AvSetMmThreadCharacteristicsW`).
- Add `OutOfProcessPluginNode` implementing `IPluginNode` and `PluginSandboxManager` so `AudioEngine`, `MixerDag`, `ProjectState`, and `OfflineExporter` operate identically across isolation modes with zero DSP rewrites.
- Support three runtime isolation modes via `:sandbox <per-plugin|shared|off>`, defaulting to `per-plugin`:
  - `per-plugin`: one `leeos_plugin_host` process per plugin instance.
  - `shared`: one `leeos_plugin_host` process shared across all sandboxed plugins.
  - `off`: legacy in-process hosting.
- Switch sandboxed native plugin GUIs (`go`) to worker-owned floating top-level windows (avoiding cross-process X11 XEmbed focus/scaling bugs on tiling WMs and Wayland while remaining portable to Windows HWND), with IPC-based focus restoration back to LeeOsDAW in Normal mode on close or `Ctrl-Esc`.
- Cache last known valid plugin state bytes in LeeOsDAW, detect dead/hung workers cleanly (outputting silence without blocking the RT audio thread), surface visible `CRASHED` indicators in the Channel Rack, Mixer, and Statusline, and provide one-action crash recovery (`gr` in Normal mode or `:reload`).
- Keep full testability via `MockPluginHostTransport` and deterministic worker self-test flags (`--self-test-crash-audio`, `--self-test-crash-gui`, `--self-test-hang-audio`).

## Capabilities

### New Capabilities
- *(None — extends existing `plugin-hosting` and `vim-workspace` specifications.)*

### Modified Capabilities
- `plugin-hosting`: Add out-of-process live sandboxing with three isolation modes (`per-plugin`, `shared`, `off`), bounded-deadline shared-memory RT IPC, crash survival with host-side state caching and reload recovery, and update pop-out native plugin GUI behavior to worker-owned floating windows with IPC focus escape.
- `vim-workspace`: Add `:sandbox` and `:reload` Ex commands, the `gr` Normal-mode reload shortcut on focused Channel Rack or Mixer FX slots, and visible `CRASHED` slot indicators with statusline crash alerts.

## Impact

- **Build & Binaries:** `CMakeLists.txt` adds the `leeos_plugin_host` executable target and links POSIX/Win32 transport sources per platform.
- **Engine & Transport:** New `src/engine/PluginHostProtocol.h`, `src/engine/IPluginHostTransport.h`, `src/engine/PosixPluginHostTransport.h/.cpp`, `src/engine/OutOfProcessPluginNode.h/.cpp`, `src/engine/PluginSandboxManager.h/.cpp`, and `src/host/main.cpp`.
- **Logging:** Extend `RtDiagKind` in `src/engine/Logger.h/.cpp` with `PluginWorkerTimeout` and `PluginWorkerCrashed`.
- **Model & Commands:** Extend `ProjectCommand`, `CommandParser`, `ModalInputRouter`, `PluginCatalog`, and `ProjectState` for sandbox policy, health polling, state caching, and reload dispatch.
- **UI:** Update `ChannelRackPane`, `MixerPane`, `StatuslineBar`, and `WorkspaceComponent` for `CRASHED` indicators and worker GUI focus-restore IPC.
- **Tests & Docs:** Add unit, transport, crash-survival integration, soak, and sanitizer tests (plus `[.host_decent]` sandbox survival verification), and update `docs/wiki/` and `README.md`.
- **Existing V1 API Compatibility:** `IPluginNode`, `AudioEngine`, `MixerDag`, `OfflineExporter`, and `.leeos` v2 project files remain compatible without breaking schema changes.
