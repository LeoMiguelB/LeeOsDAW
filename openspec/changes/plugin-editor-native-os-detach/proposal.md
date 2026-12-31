# Proposal

## Why

The plugin editor **Detach** control does not produce an independent native OS window. It only rewrites X11/Win32 hints on the window that is already open, and on Linux that update does not call `setAlwaysOnTop` and does not withdraw/remap the window, so tiling window managers keep the editor where it was. Closing that window must keep hiding only the editor while the plugin stays loaded on its channel or mixer slot.

## What Changes

- Make **Detach** (header button, `Ctrl-Shift-d`, `:editor detach` / `:editor toggle`, and the Fuzzy Palette action) turn the open editor into its own native top-level OS window for every plugin editor: in-process built-in and headless views, and external CLAP, VST3, and LV2 editors in-process or sandboxed.
- **Attach** keeps today's overlay: centered over the DAW, following DAW move/resize, transient-parent hint, and above the DAW.
- Closing the detached native window, the header **Close** button, or `Ctrl-Esc` hides the editor and returns keyboard focus to the DAW in Normal mode. The plugin instance stays loaded and continues to process audio.
- The header controls stay hittable above the plugin's native child window.

This replaces the detach half of the still-open change `clap-gui-attach-detach-and-rt-deadline`. That change's requirement text treats detach as a hint toggle on the same window. This change's modified requirement is the full desired behavior, including the overlay mode from that change, so archive order does not drop either behavior.

## Capabilities

### New Capabilities

### Modified Capabilities

- `plugin-hosting`: Pop-out editors gain a real native-OS detached window for built-in and external plugins, and closing that window only dismisses the editor.

## Impact

- UI: `src/ui/PluginEditorWindow.h/.cpp`, `src/ui/WorkspaceComponent.h/.cpp`
- Sandboxed editors: `src/host/main.cpp`, `src/engine/OutOfProcessPluginNode.h/.cpp`, `src/engine/PluginHostProtocol.h` (only if the existing `SetEditorAttached` payload cannot express a remap)
- Tests: `tests/test_ui_smoke.cpp`, `tests/test_plugin_hosting.cpp`, `tests/test_plugin_sandbox.cpp`
- Docs: `docs/wiki/Plugins-and-Workflow.md`, `docs/wiki/Ex-Commands-Reference.md`, `docs/wiki/Modes-and-Keybindings.md`, `docs/index.md`, `docs/keywords.md`, `docs/workflows/use-plugins.md`, `README.md`
- No change to plugin load, unload, scan, or the real-time worker audio deadline
