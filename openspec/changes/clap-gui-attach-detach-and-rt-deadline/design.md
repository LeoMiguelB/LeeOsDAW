# Design

## Overview

This change fixes three production issues in plugin hosting while preserving 100% process isolation and zero-allocation RT audio guarantees:

1. **Native CLAP GUI Hosting + Non-Silent `OpenEditor` Errors**
2. **Attached (Overlay) vs. Detached Plugin GUI (`WorkerEditorWindow` + `PluginEditorWindow` + IPC)**
3. **Dynamic Buffer-Scaled RT Worker Audio Deadline**

```mermaid
flowchart LR
    DAW["WorkspaceComponent / MainWindow"] -->|"OpenEditor(title, bounds, attached, parentHandle)"| Node["OutOfProcessPluginNode"]
    DAW -->|"SetEditorBounds(x, y, w, h)"| Node
    DAW -->|"SetEditorAttached(attached, bounds, parentHandle)"| Node
    Node -->|"Control socket IPC"| Worker["leeos_plugin_host"]
    Worker -->|"Ack(status, errorString)"| Node
    Worker -->|"EditorClosed / EditorAttachedChanged"| Node
    Worker --> Win["WorkerEditorWindow (Header: Attach/Detach + Close)"]
    Win --> ClapGui["ClapGuiComponent (clap_plugin_gui_t)"]
    Win --> JuceGui["AudioProcessorEditor (VST3/LV2)"]
```

## 1. Native CLAP GUI Wrapper & Per-Instance `clap_host_t`

- **Per-instance `clap_host_t`**: Currently `ClapPluginHost::loadPlugin` passes a single `static clap_host_t defaultHost` with `host_data = nullptr`. Each `ClapPluginNode` will own a `std::unique_ptr<clap_host_t>` whose `host_data` points to `ClapPluginNode*` (cleared in `~ClapPluginNode()` before `plugin_->destroy()`).
- **Platform API selection**: Pure helper `selectClapGuiApi()` selects `CLAP_WINDOW_API_X11` on Linux (`__linux__`) and `CLAP_WINDOW_API_WIN32` on Windows (`_WIN32`).
- **`ClapGuiComponent` (`juce::Component`)**:
  - Holds a `std::weak_ptr<ClapGuiHostBridge>` (owned by `ClapPluginNode`) so plugin unload safely detaches before component destruction and vice versa.
  - On `createJuceEditorComponent()`: validates `plugin_ != nullptr && extGui_ != nullptr`, checks `extGui_->is_api_supported(plugin_, api, false)`, calls `extGui_->create(plugin_, api, false)`, queries `extGui_->get_size`, and stores initial size (defaulting to `640x480` if `get_size` returns false or 0). Sets `lastEditorError_` with a descriptive reason on any failure.
  - Attaches native handle in `parentHierarchyChanged()` / `visibilityChanged()` once `getPeer() != nullptr`: extracts `getPeer()->getNativeHandle()`, populates `clap_window_t` (`x11` or `win32`), calls `set_parent(plugin_, &win)` and `show(plugin_)`, and stores `attached_ = true`.
  - On `resized()`: if `attached_` and `extGui_->can_resize` / `set_size` is present, adjusts size via `adjust_size` (if provided) and calls `set_size(plugin_, w, h)`.
  - On destructor (or plugin teardown): if `guiCreated_`, calls `hide(plugin_)` (if shown) and `destroy(plugin_)` exactly once, clearing the bridge pointer.
  - **`clap_host_gui_t` callbacks**: `resize_hints_changed`, `request_resize`, `request_show`, `request_hide`, and `closed` marshal safely onto the JUCE message thread via `juce::MessageManager::callAsync` guarded by `std::weak_ptr<ClapGuiHostBridge>` (so callbacks arriving after teardown are harmless no-ops).
- **Non-silent `OpenEditor` errors**:
  - `IPluginNode` gains `virtual std::string lastEditorError() const { return {}; }` so `ClapPluginNode` and `OutOfProcessPluginNode` report structured failure reasons.
  - In `src/host/main.cpp` `ControlMsgKind::OpenEditor`: every error path (`no plugin`, `no editor`, `createJuceEditorComponent() == nullptr` with `plugin->lastEditorError()`, malformed payload) sends `Ack(-1)` with the UTF-8 error string as payload and writes to `stderr` / worker log.
  - In `OutOfProcessPluginNode::openExternalEditor`: extracts the `Ack` error string (or transport timeout / crash error), stores it in `lastEditorError_`, logs `Logger::instance().logError("plugin", ...)`, and returns `false`.
  - In `WorkspaceComponent::openPluginEditorWindow`: on failure, surfaces the error via `state_.applyCommand(cmd::ShowStatusMessage{err, true})` so the DAW statusline immediately displays why opening failed.

## 2. Attached (Overlay) vs. Detached Plugin GUI & IPC

- **Zero cross-process XEmbed**: The worker continues to own its own top-level `WorkerEditorWindow` to preserve Wayland/tiling-WM compatibility and 100% crash isolation.
- **Protocol extensions (`PluginHostProtocol.h`)**:
  - `EditorHostBounds { int32_t x, y, width, height; }`
  - `OpenEditorPayload`: `EditorHostBounds hostBounds`, `uint64_t parentWindowHandle`, `uint8_t attached`, plus length-prefixed `title` string.
  - New `ControlMsgKind` values:
    - `SetEditorBounds = 22` (`EditorHostBounds` payload)
    - `SetEditorAttached = 23` (`SetEditorAttachedPayload { EditorHostBounds hostBounds; uint64_t parentWindowHandle; uint8_t attached; }`)
    - `EditorAttachedChanged = 24` (unsolicited worker -> DAW notification with `uint8_t attached` when user toggles Attach/Detach inside `WorkerEditorWindow`)
  - Pure encode/decode helpers (`encodeOpenEditorPayload`, `decodeOpenEditorPayload`, `encodeSetEditorAttachedPayload`, `decodeSetEditorAttachedPayload`, `computeCenteredOverlayPosition`) live in `PluginHostProtocol.h` for direct unit testing.
- **Window behavior (`WorkerEditorWindow` & `PluginEditorWindow`)**:
  - Compact 26 px dark header bar above the plugin editor content with title, **`Detach` / `Attach`** toggle button, and **`Close`** button.
  - Keyboard shortcuts: `Ctrl-Esc` closes and returns focus to DAW `NORMAL` mode; `Ctrl-Shift-d` toggles Attached/Detached.
  - **Attached mode (default)**:
    - Computes centered bounds over `hostBounds` via `computeCenteredOverlayPosition`.
    - Sets `setAlwaysOnTop(true)`.
    - Applies OS transient-parent hint when peer exists:
      - Linux X11: `XSetTransientForHint(display, childWin, parentWin)` via runtime `dlsym` (`libX11.so.6`) or Xlib so we don't require extra link flags and fail gracefully on Wayland/headless.
      - Windows: `SetWindowLongPtrW(childHwnd, GWLP_HWNDPARENT, static_cast<LONG_PTR>(parentHwnd))`.
    - Re-centers automatically on `SetEditorBounds` IPC (sent when `WorkspaceComponent` moves/resizes or `MainWindow::moved()` fires).
  - **Detached mode**:
    - Clears transient-parent hint (`XDeleteProperty` for `WM_TRANSIENT_FOR` on X11; `SetWindowLongPtrW(..., 0)` on Windows).
    - Sets `setAlwaysOnTop(false)`.
    - Stops following DAW bounds so the user or tiling WM can move/tile it freely.
- **DAW Controls**:
  - `ProjectState` tracks `pluginEditorAttached_` (default `true`) and persists it cleanly via a lightweight preference or session state (and exposes `setPluginEditorAttached` / `pluginEditorAttached()`).
  - `cmd::SetPluginEditorAttached { EditorAttachAction action; }` (`Attach`, `Detach`, `Toggle`) added to `ProjectCommand.h`, parsed from `:editor <attach|detach|toggle>` in `CommandParser.cpp`, handled in `ProjectState.cpp` (with callback to `WorkspaceComponent` to immediately apply `SetEditorAttached` to any open worker or in-process editor window).
  - Fuzzy Palette (`/`) exposes `Toggle Plugin Editor Attach/Detach` (`:editor toggle`).

## 3. Dynamic RT Worker Audio Deadline

- Pure deterministic helper in `PluginHostProtocol.h`:
  ```cpp
  inline constexpr uint64_t kMinLiveRtTimeoutNs = 2'000'000ull;   // 2 ms
  inline constexpr uint64_t kMaxLiveRtTimeoutNs = 18'000'000ull;  // 18 ms

  inline uint64_t computeLiveRtTimeoutNs(double sampleRate, int maxBlockSize) noexcept
  {
      const double sr = (sampleRate > 0.0) ? sampleRate : 48000.0;
      const int bs = (maxBlockSize > 0) ? maxBlockSize : 128;
      const double budgetNs = (static_cast<double>(bs) / sr) * 1'000'000'000.0;
      const uint64_t scaled = static_cast<uint64_t>(budgetNs * 0.75);
      return std::clamp(scaled, kMinLiveRtTimeoutNs, kMaxLiveRtTimeoutNs);
  }
  ```
- At `48000 Hz`:
  - `64` samples -> `1.0 ms` -> clamped to `2 ms` (`2,000,000 ns`)
  - `128` samples -> `2.0 ms` -> `2 ms` (`2,000,000 ns`)
  - `512` samples -> `8.0 ms` -> `8 ms` (`8,000,000 ns`)
  - `1024` samples -> `16.0 ms` -> `16 ms` (`16,000,000 ns`)
  - `2048` samples -> `32.0 ms` -> clamped to `18 ms` (`18,000,000 ns`)
- `OutOfProcessPluginNode` stores `std::atomic<uint64_t> liveRtTimeoutNs_{kMinLiveRtTimeoutNs}` updated in `loadIntoCurrentSession` and `prepare`, plus `std::atomic<uint64_t> testRtTimeoutOverrideNs_{0}` (`setLiveRtTimeoutOverrideNsForTest`) so tests can override explicitly when needed. `processBlock` reads atomics with `memory_order_relaxed` (zero locks, zero allocations). Offline bounce mode still returns `kOfflineRtTimeoutNs` (`500 ms`).

## Unit-Test Seams & Headless Verification Boundaries

- **Pure unit seams (no X11/audio hardware required)**:
  - `computeLiveRtTimeoutNs(sampleRate, maxBlockSize)` tested across `64`, `128`, `512`, `1024`, `2048` buffers and edge cases.
  - `encodeOpenEditorPayload` / `decodeOpenEditorPayload`, `encodeSetEditorAttachedPayload` / `decodeSetEditorAttachedPayload`, `computeCenteredOverlayPosition` round-trip tests in `tests/test_plugin_sandbox.cpp`.
  - `ClapPluginNode` GUI guard test (synthetic `clap_plugin_t` + `clap_plugin_gui_t` mock verifying `is_api_supported`, `create`, `get_size`, `hide`, `destroy`, unsupported-API error string, and safe destruction before peer attachment / after plugin unload) in `tests/test_plugin_hosting.cpp`.
  - `CommandParser` `:editor attach|detach|toggle` and invalid usage tests in `tests/test_vim_router.cpp`.
- **Headless integration & UI smoke seams**:
  - `OutOfProcessPluginNode` with `MockPluginHostTransport` testing non-silent `OpenEditor` error string propagation, `Logger` `ERROR` `"plugin"` logging, `SetEditorBounds` / `SetEditorAttached` IPC emission, and live/override/offline RT deadlines.
  - Offscreen `1280x720` `WorkspaceComponent` UI smoke test in `tests/test_ui_smoke.cpp` verifying `:editor attach|detach|toggle`, Fuzzy Palette action, and statusline error surfacing on failed `OpenEditor` with zero real X11 windows.
- **Sanitizer & regression verification matrix (run locally)**:
  - `default`, `radsan`, `asan-ubsan`, `tsan` CMake presets; Phase 1–3 golden null tests (`< 1e-6f`) and soak tests.
