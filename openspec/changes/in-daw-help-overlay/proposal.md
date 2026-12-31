# Proposal: In-DAW Help Overlay with Vim Motions (GitHub #12)

Explore note: checked `fl-vim-daily-driver-fixes`; its "#12" is an older
internal Piano Roll ergonomics item, unrelated to GitHub #12. New change.

## Why

F1 opens a separate native OS window (`HelpWindow`, `juce::DocumentWindow`)
created eagerly in the `WorkspaceComponent` constructor (steals focus at
startup), draws only the first 8 lines per page with no scrolling, accepts
only arrows/`Ctrl-1..9`/`q`/`Esc`/`F1`, and shows hardcoded strings while
`src/ui/help_pages/*.md` is never loaded. There is no `:help` command and the
modal router does not know help exists.

## What Changes

- New pure/testable `HelpModel` (pages/lines, scroll offset, page index,
  count/`gg` pending state) in the style of `SamplePickerModel`, wired through
  `ModalInputRouter` as `InputMode::Help` with exact prior-mode restore.
- New `HelpOverlay` component: dimmed scrim + centred modal mirroring
  `SamplePickerOverlay` layout and `Theme` colours, header with page
  indicator, footer legend matching actual bindings.
- Entry points: `F1` (any mode, toggles), `?` in NORMAL, `:help [page]`.
- Motions: `j`/`k`/arrows line scroll with counts (`5j`), `Ctrl-d`/`Ctrl-u`
  half-page, `gg`/`G` top/bottom, `h`/`l` and `[/` / `]/` prev/next page,
  `q`/`Esc`/`F1` close restoring prior mode/focus; all other keys swallowed.
- Content single source: `src/ui/help_pages/*.md` embedded at build time by
  CMake into a generated `HelpPagesData.cpp`; hardcoded strings removed.
- Delete `HelpWindow.h/.cpp`, eager creation, CMake entry.

## Capabilities

### Modified Capabilities
- `vim-workspace`: Add `HELP` input mode, in-DAW help overlay, Vim help
  motions, `:help` ex-command, and embedded help-page content.

## Impact

- **Model**: `src/model/HelpModel.h/.cpp` (new, pure), `src/model/ProjectCommand.h`
  (`InputMode::Help`, `KeyInput::isFunction1`, `cmd::OpenHelp`),
  `src/model/ModalInputRouter.h/.cpp`, `src/model/ProjectState.h/.cpp`
  (non-undoable `OpenHelp` + request seam), `src/model/CommandParser.cpp`.
- **UI**: `src/ui/HelpOverlay.h/.cpp` (new), `src/ui/WorkspaceComponent.h/.cpp`,
  `src/ui/Theme.h`; delete `src/ui/HelpWindow.h/.cpp`.
- **Build**: `CMakeLists.txt` generates embedded help data from
  `src/ui/help_pages/*.md`; adds `HelpModel.cpp` (engine) and
  `HelpOverlay.cpp` (ui); removes `HelpWindow.cpp`.
- **Tests**: `tests/test_help_model.cpp` (unit) + offscreen UI smoke cases in
  `tests/test_ui_smoke.cpp`.
- **Docs**: `docs/wiki/Modes-and-Keybindings.md`, `docs/wiki/Ex-Commands-Reference.md`,
  task-based docs (`docs/index.md`, `docs/keywords.md`, `docs/workflows/`),
  `README.md` links if affected.

## Out of Scope

In-help `/` search, mouse text selection/copy beyond wheel/click-close parity,
rewriting help prose.
