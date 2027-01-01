# Tasks

## 1. Restore workspace focus after main-window interaction

- [x] 1.1 Reassert `WorkspaceComponent` keyboard focus on mouse-down anywhere in the main window without closing the plugin editor or changing input mode; add a headless UI smoke regression that opens an editor, simulates a pane click, enters PLAY mode, and verifies a mapped key triggers a live note on the selected plugin channel in CI.
- [x] 1.2 Cover the no-editor path, editor-close focus restoration, and `heldKeys_` repeat suppression in UI smoke tests; verify existing PLAY routing remains unchanged in CI.

## 2. Verify live-note delivery to plugin instruments

- [x] 2.1 Add an `AudioEngine::processBlock` test that applies `cmd::TriggerLiveNote` to a plugin instrument channel and verifies exactly one plugin `NoteOn` via a counting test plugin; verify the test passes in CI without audio hardware.

## 3. Update user documentation

- [x] 3.1 Document restoring focus by clicking the main DAW and then using PLAY-mode keys in `docs/wiki/Plugins-and-Workflow.md`, `docs/wiki/Modes-and-Keybindings.md`, `docs/workflows/use-plugins.md`, and `docs/workflows/navigate-and-customize.md`; update `docs/index.md`, `docs/keywords.md`, and the related `README.md` links/summary, verifying all references point to existing pages.
