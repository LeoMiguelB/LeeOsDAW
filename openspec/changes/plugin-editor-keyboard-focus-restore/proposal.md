# Proposal

## Why

Opening a plugin editor can leave keyboard focus on its separate native window, and clicking back into the DAW does not restore focus because the Channel Rack opts out of keyboard focus. As a result, PLAY-mode QWERTY notes stop reaching the workspace despite the live-note and plugin-routing paths already working.

## What Changes

- Restore `WorkspaceComponent` keyboard focus when the user interacts with the main DAW window while a plugin editor is open.
- Preserve the existing editor-close focus restoration, PLAY-mode routing, and held-key repeat suppression.
- Add UI and engine regression tests for restored PLAY input and live-note delivery to a plugin instrument.
- Document the focus-return behavior in the plugin and workspace workflows.

## Capabilities

### New Capabilities

None.

### Modified Capabilities

- `plugin-hosting`: Main-window interaction restores workspace keyboard focus while a plugin editor is open.
- `vim-workspace`: PLAY-mode note keys reach the selected channel after returning focus from a plugin editor.

## Impact

- UI focus and event handling in `src/ui/WorkspaceComponent.*` and possibly the relevant pane mouse handlers.
- Regression coverage in `tests/test_ui_smoke.cpp` and `tests/test_engine_and_state.cpp`.
- Plugin/workspace user documentation in `docs/wiki/`, `docs/workflows/`, `docs/index.md`, `docs/keywords.md`, and `README.md`.
