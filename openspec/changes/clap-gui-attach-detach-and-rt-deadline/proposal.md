# Proposal

## Why

Opening native CLAP plugin GUIs currently fails silently in `per-plugin` sandbox mode because `ClapPluginNode` inherits `createJuceEditorComponent() { return nullptr; }` and `leeos_plugin_host` replies `Ack(-1)` with no error string or log entry. In addition, worker-owned plugin windows always spawn detached without following the DAW window (causing tiling WMs to tile them or drop them behind the DAW), and `OutOfProcessPluginNode` uses a fixed `2 ms` RT wait deadline that triggers false `PluginWorkerTimeout (detail=2000)` warnings at larger audio buffers (e.g. `1024` samples / `21.33 ms` at `48 kHz`).

## What Changes

- Implement native `clap_plugin_gui_t` hosting in `ClapPluginNode::createJuceEditorComponent()` using a JUCE `Component` wrapper supporting `CLAP_WINDOW_API_X11` (Linux) and `CLAP_WINDOW_API_WIN32` (Windows), per-instance `clap_host_t` with `clap_host_gui_t` callbacks safely marshaled onto the JUCE message thread, and guarded teardown.
- Return descriptive error strings in `ControlMsgKind::OpenEditor` `Ack` payloads, log `ERROR` `"plugin"` entries via `Logger`, and surface failures in the DAW statusline (`WorkspaceComponent`).
- Extend `PluginHostProtocol.h` (`OpenEditor` payload + `SetEditorBounds` and `SetEditorAttached` control messages) so `WorkerEditorWindow` (and in-process `PluginEditorWindow`) supports **Attached (Overlay)** mode by default — centered over the DAW bounds, tracking DAW move/resize, `setAlwaysOnTop(true)`, OS transient-parent hints (`WM_TRANSIENT_FOR` on X11 / `GWLP_HWNDPARENT` on Windows), and a compact header bar with `Detach`/`Attach` (`Ctrl-Shift-d`) and `Close` (`Ctrl-Esc`) — plus **Detached** mode as a normal movable/tilable top-level window.
- Add Ex command `:editor <attach|detach|toggle>`, `cmd::SetPluginEditorAttached`, session/default preference persistence, and Fuzzy Palette (`/`) exposure.
- Compute `OutOfProcessPluginNode`'s live RT worker deadline dynamically on `prepare(sampleRate, maxBlockSize)` via `clamp(0.75 * (maxBlockSize / sampleRate), 2 ms, 18 ms)` while preserving explicit test overrides and the `500 ms` offline export deadline.

## Capabilities

### New Capabilities

### Modified Capabilities
- `plugin-hosting`: Native CLAP GUI embedding (`clap_plugin_gui_t` + `clap_host_gui_t`), non-silent `OpenEditor` error reporting/logging, Attached (Overlay) vs. Detached plugin GUI windows with `:editor <attach|detach|toggle>` and `Ctrl-Shift-d`, and dynamic buffer-scaled RT worker audio deadline.

## Impact

- Engine & IPC: `src/engine/PluginNode.h`, `src/engine/ClapPluginHost.h/.cpp`, `src/engine/PluginHostProtocol.h`, `src/engine/OutOfProcessPluginNode.h/.cpp`
- Plugin host worker: `src/host/main.cpp`
- Model & UI: `src/model/ProjectCommand.h`, `src/model/CommandParser.cpp`, `src/model/ProjectState.h/.cpp`, `src/ui/PluginEditorWindow.h/.cpp`, `src/ui/WorkspaceComponent.h/.cpp`, `src/main.cpp`
- Tests: `tests/test_plugin_sandbox.cpp`, `tests/test_plugin_hosting.cpp`, `tests/test_vim_router.cpp`, `tests/test_ui_smoke.cpp`
- Docs: `docs/wiki/Plugins-and-Workflow.md`, `docs/wiki/Ex-Commands-Reference.md`, `docs/wiki/Modes-and-Keybindings.md`, `docs/index.md`, `docs/keywords.md`, `docs/workflows/use-plugins.md`, `README.md`
