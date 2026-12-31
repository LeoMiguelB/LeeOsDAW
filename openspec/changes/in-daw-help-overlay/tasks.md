# Tasks: In-DAW Help Overlay (GitHub #12)

## 1. Pure HelpModel + embedded content

- [x] 1.1 Add `src/model/HelpModel.h/.cpp`: page parsing from raw texts,
  scroll/page/count/`gg`/`[`-prefix state, `handleKey` motions with clamping,
  `embeddedHelpPageTexts()` declaration + `setEmbeddedPages()`; verify via
  unit tests in `tests/test_help_model.cpp` (clamping, counts, half-page,
  gg/G, page bounds/switching, close keys, key swallowing).
- [x] 1.2 CMake: glob sorted `src/ui/help_pages/*.md` (`CONFIGURE_DEPENDS`),
  generate `HelpPagesData.cpp` raw-string embedding into `leeos_engine`,
  add `HelpModel.cpp`; verify embedded texts equal on-disk md files in tests.

## 2. Router, commands, state

- [x] 2.1 `InputMode::Help` + `inputModeName` + `KeyInput::isFunction1` +
  `cmd::OpenHelp{pageIndex}` in `ProjectCommand.h`; non-undoable in
  `ProjectState` with `helpRequest_`/`consumeHelpRequest()` seam.
- [x] 2.2 `ModalInputRouter`: `openHelp`/`closeHelp` prior-mode restore,
  `?` in NORMAL emits `OpenHelp`, Help-mode key swallowing and Escape close,
  `Ctrl-T` exclusion; verify via `tests/test_help_model.cpp` router cases.
- [x] 2.3 `CommandParser`: `:help [page]` -> `cmd::OpenHelp`; verify parse
  tests (valid, page arg, usage error).

## 3. UI overlay and workspace wiring

- [x] 3.1 Add `HelpOverlay.h/.cpp` (scrim + centred modal, header page
  indicator, footer legend, wheel + click-close, `simulateWheelScroll`,
  `visibleLines()`); add `Theme` Help colour case.
- [x] 3.2 `WorkspaceComponent`: own `HelpModel` loaded from embedded pages,
  child overlay shown in `refreshViews`/`resized`, F1 toggle from any mode,
  Help-mode key intercept before router, consume `OpenHelp` requests in
  handle/dispatch paths, close restores mode/focus.
- [x] 3.3 Delete `HelpWindow.h/.cpp`, eager ctor creation, hardcoded pages,
  CMake entry; verify zero references remain (`grep HelpWindow`).

## 4. Verification and docs

- [ ] 4.1 Offscreen UI smoke in `tests/test_ui_smoke.cpp`: opens via
  `?`/`F1`/`:help`, renders offscreen, scrolls/pages, closes restoring exact
  prior mode (incl. VISUAL), no OS window. Smoke test written; execution is
  CI-only per repo rule (no local builds/test runs).
- [x] 4.2 Docs: `docs/wiki/Modes-and-Keybindings.md` (HELP mode + bindings),
  `docs/wiki/Ex-Commands-Reference.md` (`:help`), task-based
  `docs/index.md`/`docs/keywords.md`/`docs/workflows/`, `README.md` links.
