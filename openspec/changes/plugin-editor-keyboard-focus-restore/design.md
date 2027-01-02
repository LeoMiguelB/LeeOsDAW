# Design

## Context

`WorkspaceComponent` owns `keyPressed`, PLAY-mode key-repeat tracking, and the live-note dispatch path. Pane mouse handlers already synchronize cursor focus through workspace callbacks, but that path does not currently reclaim keyboard focus. The plugin editor is a separate native window; its close callback already returns focus to the workspace.

## Goals / Non-Goals

**Goals:**
- Route mouse interaction anywhere in the main DAW window back to `WorkspaceComponent` for keyboard input.
- Keep the editor open and retain the current modal input mode when focus is restored.
- Verify both UI key delivery and engine live-note delivery with deterministic, headless tests.

**Non-Goals:**
- Forward arbitrary keys from plugin editors or change editor shortcut behavior.
- Change PLAY mappings, channel selection, held-key suppression, or plugin-note routing.
- Embed or redesign plugin editor windows.

## Decisions

- Use a workspace-owned mouse-down focus-restoration path covering the workspace and its interactive child panes. Keep keyboard focus on `WorkspaceComponent`; do not make `ChannelRackPane` or other panes independent keyboard-focus owners. Existing pane cursor synchronization and mouse command dispatch remain unchanged.
- Restore focus without closing the editor or changing the router's active mode. Keep the existing editor-close callback as the separate path that closes the editor and returns to Normal mode.
- Extend the UI smoke test with a headless focus-restoration seam: open a test plugin editor, simulate main-window interaction, enter PLAY mode, and assert a live note reaches the selected plugin channel. Extend engine coverage by processing a `TriggerLiveNote` through `AudioEngine::processBlock` and counting the plugin's `NoteOn`.
- Keep validation hardware-independent: use the existing JUCE UI smoke harness and a counting test plugin; no audio device, real plugin binary, or display server is required.

## Risks / Trade-offs

- [Risk] Focus restoration could interfere with editing in an interactive child control → Mitigation: restore the workspace as the keyboard event owner only on main-window mouse-down; preserve existing mouse actions and modal routing.
- [Risk] A test could verify the live-note pipeline without proving the focus hook ran → Mitigation: make the UI regression explicitly simulate a main-window child interaction between opening the editor and sending the PLAY-mode key.
- [Risk] Focus restoration might clear or duplicate held notes → Mitigation: leave `heldKeys_`, key-up polling, and `AllNotesOff` behavior unchanged, and retain repeat-suppression assertions in UI coverage.

## Migration Plan

No persisted data, plugin protocol, or public key mapping changes. Rollback consists of reverting the focus-restoration path and its tests; existing editor-close focus restoration remains intact.
