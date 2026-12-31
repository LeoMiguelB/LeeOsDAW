# Design: In-DAW Help Overlay (GitHub #12)

## Context

`HelpWindow` is a `juce::DocumentWindow` created eagerly in the
`WorkspaceComponent` ctor, draws 8 lines, hardcoded text. Reference patterns:
`SamplePickerModel`/`SamplePickerOverlay` (pure model + scrim modal +
`InputMode::SamplePicker` + `cmd::OpenSamplePicker` + `ProjectState` request
seam consumed by `WorkspaceComponent`), `PathsManager` (simplest modal),
`FuzzyPaletteOverlay` (centred bounds in `WorkspaceComponent::resized`).

```mermaid
flowchart LR
    subgraph entry["Entry points"]
        F1["F1 KeyInput.isFunction1"]
        Q["? in NORMAL (router)"]
        EX[":help [page] (CommandParser)"]
    end
    F1 --> WS["WorkspaceComponent::handleKeyInput"]
    Q -->|cmd::OpenHelp| PS["ProjectState helpRequest_"]
    EX -->|cmd::OpenHelp| PS
    PS --> WS
    WS <-->|InputMode::Help, prior-mode restore| R["ModalInputRouter"]
    WS --> HM["HelpModel (pure, leeos_engine)"]
    HM --> HO["HelpOverlay (leeos_ui, child component)"]
    MD["src/ui/help_pages/*.md"] -->|CMake file READ, generated HelpPagesData.cpp| HM
```

## Model seam (headless, no JUCE GUI)

`HelpModel` (in `leeos_engine`, like `SamplePickerModel`): pages parsed from
raw texts (`# Title` first line), `pageIndex_`, `scrollOffset_`,
`pendingCount_`, `gPending_`, `bracketPending_`, `lastVisibleRows_`.
`handleKey(const KeyInput&, int visibleLines) -> HelpKeyResult{handled, closeModal}`:
digits accumulate count; `j`/Down/`k`/Up scroll by count; `Ctrl-d`/`Ctrl-u`
half-page (visible/2, min 1, times count); `gg` top, `G` bottom; `h`/Left and
`[/` previous page, `l`/Right and `]/` next page (by count, clamped, resets
scroll); `q`/`Esc`/`isFunction1` set `closeModal`; everything else swallowed
(`handled=true`, no leak). Scroll clamps to `[0, max(0, lines-visible)]` after
every mutation and when visible-lines changes. `embeddedHelpPageTexts()`
declares the build-generated texts; `HelpModel::setEmbeddedPages()` loads them.

## Router / state seams

- `InputMode::Help` appended to enum; `inputModeName` -> `"HELP"`; `Theme`
  mode colour case.
- Router stores `helpReturnMode_`; `openHelp(page)` records current mode
  (no-op record when already in Help), clears count/prefixes;
  `closeHelp()` restores recorded mode (never Help itself).
- Router `handleNormal`: `?` -> `openHelp()` + emit `cmd::OpenHelp{0}`.
  Router `handleKey` in Help mode returns `{}` (Workspace intercepts first,
  like SamplePicker); top-level Escape in Help closes to return mode;
  `Ctrl-T` PLAY toggle excluded in Help.
- `cmd::OpenHelp{int pageIndex}` non-undoable in `ProjectState`; apply sets
  `helpRequest_`; `consumeHelpRequest()` mirrors PathsManager seam.
- `KeyInput::isFunction1` carries F1 through the headless key seam
  (`WorkspaceComponent::keyPressed` maps F1; tests use `handleKeyInput`).
- CommandBar `:help` needs no special case: Enter already returns router to
  NORMAL before dispatch, so return-mode records NORMAL.

## UI seam

`HelpOverlay`: full-bounds child component (never a top-level window),
`setWantsKeyboardFocus(false)`, scrim `0x940a0b10`, centred modal clamped like
`SamplePickerOverlay::computeLayout`, header `HELP` + page indicator chip
(`Page n/N - Title`), monospace lines from `scrollOffset_`, scrollbar thumb,
footer legend exactly matching HelpModel bindings. `setViewData(const HelpModel&)`,
`visibleLines()` computed from same layout constants paint uses (single
`computeLayout`), `simulateWheelScroll`, mouse wheel -> callback scroll,
click outside modal -> `onClose`. Workspace owns `HelpModel` + overlay,
loads embedded pages in ctor (no window creation), shows/hides in
`refreshViews`, intercepts keys before router when mode==Help, toggles on F1
from any mode, restores focus/mode on close via router.

## Build embedding

CMake globs sorted `src/ui/help_pages/*.md`, reads each, and writes
`${CMAKE_CURRENT_BINARY_DIR}/generated/HelpPagesData.cpp` using raw-string
literals with a collision-checked delimiter, defining
`leeos::embeddedHelpPageTexts()`. Generated file added to `leeos_engine`;
`CONFIGURE_DEPENDS` glob re-runs CMake on md edits. No runtime file IO.

## Verification

- Unit: `tests/test_help_model.cpp` — parsing, clamping, counts, half-page,
  gg/G, page bounds/switching, `[`/`]`+`/` prefixes, close keys, swallow.
- Integration: router `?` opens Help and close restores prior mode (incl.
  VISUAL via F1 path through Workspace handleKeyInput); CommandParser `:help`.
- Offscreen UI smoke (`tests/test_ui_smoke.cpp`): workspace opens overlay via
  `?`, F1 (`juce::KeyPress::F1Key`), and `:help`; renders via
  `paintEntireComponent`; scrolls to bottom page; closes restoring mode;
  overlay is a child `Component`, no `DocumentWindow` created (assert by
  construction path + visible child only). Prescribed test presets run.
- No heap/locks introduced on RT audio thread: help is UI-thread only.
