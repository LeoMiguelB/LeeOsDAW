# Spec Delta

## ADDED Requirements

### Requirement: Native CLAP plugin GUI hosting and non-silent editor error reporting
The system SHALL host native CLAP plugin GUIs via `clap_plugin_gui_t` inside a JUCE `Component` wrapper (`CLAP_WINDOW_API_X11` on Linux, `CLAP_WINDOW_API_WIN32` on Windows), marshal `clap_host_gui_t` callbacks safely onto the JUCE message thread, guard teardown against premature destruction or plugin unload, and return descriptive error strings on any `OpenEditor` failure that are logged at `ERROR` (`"plugin"`) and surfaced in the DAW statusline.

#### Scenario: Opening a native CLAP plugin editor in sandboxed or in-process mode
- **WHEN** the user opens the editor for a loaded CLAP plugin that supports the host platform GUI API
- **THEN** `ClapPluginNode::createJuceEditorComponent()` creates the native CLAP GUI view, attaches it to the JUCE peer handle, sizes and shows it cleanly, and tears it down via `hide()` and `destroy()` without leaks or dangling pointers on close

#### Scenario: Surfacing a failed editor open instead of failing silently
- **WHEN** opening a plugin editor fails (missing plugin, no editor, `createJuceEditorComponent() == nullptr`, unsupported CLAP GUI API, IPC timeout, or worker crash)
- **THEN** `leeos_plugin_host` includes a descriptive error string in the `Ack` payload, `OutOfProcessPluginNode` logs `ERROR` under category `"plugin"`, and `WorkspaceComponent` displays the failure message in the DAW statusline

### Requirement: Attached (overlay) and detached plugin GUI modes
The system SHALL preserve full process isolation for sandboxed plugin GUIs while supporting two window presentation modes — **Attached** (default) and **Detached** — controllable from the plugin window header bar (`Detach` / `Attach` button, `Ctrl-Shift-d`), Ex command (`:editor <attach|detach|toggle>`), and Fuzzy Palette (`/`), working identically for VST3, LV2, and CLAP plugins in both sandboxed and in-process modes.

#### Scenario: Opening a plugin GUI in default attached overlay mode
- **WHEN** the user opens a plugin editor while attached mode is enabled
- **THEN** the editor window opens strictly centered over the DAW window bounds with `setAlwaysOnTop(true)` and an OS transient-parent hint (`WM_TRANSIENT_FOR` on X11, `GWLP_HWNDPARENT` on Windows), re-centers automatically when the DAW moves or resizes via `SetEditorBounds` IPC, and dismisses cleanly on `Close` or `Ctrl-Esc`

#### Scenario: Toggling between attached and detached modes
- **WHEN** the user clicks `Detach`, presses `Ctrl-Shift-d`, runs `:editor detach` / `:editor toggle`, or triggers the Fuzzy Palette action
- **THEN** the editor clears its transient-parent hint and `alwaysOnTop` state to become a normal movable/tilable top-level window that stops following DAW bounds, and toggling back to `attach` re-applies centering, `alwaysOnTop`, and transient-parent hints

### Requirement: Dynamic buffer-scaled RT worker audio deadline
The system SHALL compute the live real-time IPC wait deadline for `OutOfProcessPluginNode` dynamically in `prepare(sampleRate, maxBlockSize)` as `clamp(0.75 * (maxBlockSize / sampleRate), 2 ms, 18 ms)` while allowing explicit test overrides and preserving the `500 ms` offline bounce deadline.

#### Scenario: Scaling RT deadline for large audio buffers
- **WHEN** `OutOfProcessPluginNode::prepare(48000.0, 1024)` is called for live playback
- **THEN** the live RT wait deadline scales to `16 ms` (`16,000,000 ns`) instead of `2 ms`, preventing false `PluginWorkerTimeout` warnings on heavy plugins while keeping `128`-sample buffers at the `2 ms` floor

#### Scenario: Preserving deterministic timeout self-tests and offline bounce budget
- **WHEN** offline bounce mode is enabled or a test configures an explicit RT deadline override
- **THEN** offline bounce continues to use `500 ms` (`kOfflineRtTimeoutNs`) and test overrides take precedence for fast deterministic timeout verification

## MODIFIED Requirements

### Requirement: Pop-out native plugin GUI with focus escape
The system SHALL open a hosted plugin's native editor GUI on demand (`[go]`), defaulting to Attached overlay mode centered over the DAW, with focus-escape (`Ctrl-Esc`) and attach/detach (`Ctrl-Shift-d` / `:editor`) controls. Sandboxed plugins SHALL run in a worker-owned top-level window rather than cross-process window embedding, syncing bounds, attach state, close events, and error diagnostics over IPC.

#### Scenario: Opening and dismissing a plugin GUI back to the workspace
- **WHEN** the user triggers the pop-out GUI action on a hosted CLAP, VST3, or LV2 plugin and later presses `Ctrl-Esc` or closes the plugin window
- **THEN** the plugin editor opens cleanly in Attached (or user-selected Detached) mode when supported, logs and displays any failure in the statusline, and returns keyboard focus reliably to the DAW in Normal mode
