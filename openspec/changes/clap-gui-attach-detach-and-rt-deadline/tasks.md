# Tasks

## 1. Native CLAP GUI & Non-Silent `OpenEditor` Error Logging
- [x] 1.1 Add per-instance `clap_host_t` ownership, `clap_host_gui_t` message-thread callbacks, and `ClapPluginNode::createJuceEditorComponent()` (`CLAP_WINDOW_API_X11` / `CLAP_WINDOW_API_WIN32`, lifecycle & teardown guards, `lastEditorError()`) in `src/engine/PluginNode.h` and `src/engine/ClapPluginHost.h/.cpp`
- [x] 1.2 Update `ControlMsgKind::OpenEditor` in `src/host/main.cpp`, `OutOfProcessPluginNode::openExternalEditor` in `src/engine/OutOfProcessPluginNode.h/.cpp`, and `WorkspaceComponent::openPluginEditorWindow` in `src/ui/WorkspaceComponent.cpp` to propagate descriptive `Ack` error strings, log `ERROR` `"plugin"` via `Logger`, and surface failures in the DAW statusline
- [x] 1.3 Add unit tests for `ClapPluginNode` GUI creation/teardown/unsupported-API guards in `tests/test_plugin_hosting.cpp` and non-silent `OpenEditor` error propagation + logging in `tests/test_plugin_sandbox.cpp`

## 2. Dynamic RT Worker Audio Deadline & IPC Protocol Extensions
- [x] 2.1 Add `computeLiveRtTimeoutNs`, `EditorHostBounds`, `OpenEditorPayload`, `SetEditorBounds`, `SetEditorAttached`, `EditorAttachedChanged`, and `computeCenteredOverlayPosition` encode/decode helpers in `src/engine/PluginHostProtocol.h`
- [x] 2.2 Update `OutOfProcessPluginNode` (`src/engine/OutOfProcessPluginNode.h/.cpp`) to compute the live RT deadline dynamically on `prepare(sampleRate, maxBlockSize)`, support explicit test overrides, preserve the `500 ms` offline deadline, and send `OpenEditor` / `SetEditorBounds` / `SetEditorAttached` messages
- [x] 2.3 Add unit tests for dynamic RT deadline scaling (`64`, `128`, `512`, `1024`, `2048`), test override, offline budget, and `PluginHostProtocol` round-trips in `tests/test_plugin_sandbox.cpp`

## 3. Attached (Overlay) vs. Detached Plugin GUI & DAW Controls
- [x] 3.1 Upgrade `WorkerEditorWindow` (`src/host/main.cpp`) and `PluginEditorWindow` (`src/ui/PluginEditorWindow.h/.cpp`) with Attached (Overlay) default mode (centered over DAW bounds, `setAlwaysOnTop(true)`, OS transient-parent hint on X11/Win32, auto re-center on `SetEditorBounds`), Detached mode, compact header bar (`Detach`/`Attach` + `Close`), `Ctrl-Esc`, and `Ctrl-Shift-d`
- [x] 3.2 Add `cmd::SetPluginEditorAttached`, `:editor <attach|detach|toggle>` parsing (`src/model/ProjectCommand.h`, `src/model/CommandParser.cpp`), `ProjectState` state/callback (`src/model/ProjectState.h/.cpp`), Fuzzy Palette entry + live bounds/attach forwarding (`src/ui/WorkspaceComponent.h/.cpp`, `src/main.cpp`)
- [x] 3.3 Add `CommandParser` `:editor` unit tests in `tests/test_vim_router.cpp` and offscreen `1280x720` UI smoke tests (zero real X11 windows) in `tests/test_ui_smoke.cpp`

## 4. Documentation (Both Sets, Mermaid Only, Zero ASCII Art)
- [x] 4.1 Update `docs/wiki/Plugins-and-Workflow.md`, `docs/wiki/Ex-Commands-Reference.md`, and `docs/wiki/Modes-and-Keybindings.md`
- [x] 4.2 Update `docs/index.md`, `docs/keywords.md`, `docs/workflows/use-plugins.md`, and `README.md`, and verify all markdown links resolve with zero broken links
