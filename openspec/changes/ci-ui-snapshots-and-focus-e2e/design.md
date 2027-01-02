# Design: CI UI Snapshot Artifacts, Layout Geometry Invariants, and Real Window Focus E2E Tests

## Architecture

```mermaid
flowchart LR
    T["tests/test_ui_snapshots.cpp"] --> W["WorkspaceComponent (1280x720)"]
    W --> G["paintEntireComponent(g, true)"]
    G --> I["Geometry & Non-Blank Invariants"]
    G --> E{"LEEOS_UI_SNAPSHOT_DIR set?"}
    E -->|yes| P["juce::PNGImageFormat -> ui-snapshots/*.png"]
    E -->|no| S["Skip disk write"]
    T --> F["DocumentWindow Focus Round-Trip (xvfb + openbox)"]
    P --> CI["ci.yml (default preset) -> actions/upload-artifact@v4"]
```

## Target Files & Responsibilities

| File | Action | Purpose |
|------|--------|---------|
| `tests/test_ui_snapshots.cpp` | Create | Headless snapshot rendering, geometry invariants, optional PNG export, and real `DocumentWindow` focus round-trip E2E test. |
| `CMakeLists.txt` | Edit | Add `tests/test_ui_snapshots.cpp` to `leeos_tests`. |
| `.github/workflows/ci.yml` | Edit | For `matrix.preset == 'default'` only: pass `LEEOS_UI_SNAPSHOT_DIR: ${{ github.workspace }}/ui-snapshots` during test step and add `actions/upload-artifact@v4` step for `ui-snapshots/*.png` with `if: always()`. |
| `.agents/references/golden-patterns.md` | Edit | Add `tests/test_ui_snapshots.cpp` under Section 6 (`UI Panes, Overlays & Theme`) and/or Section 7 (`Headless System, Soak & Golden Regression Tests`). |

## Detailed Design

### 1. Snapshot States (`tests/test_ui_snapshots.cpp`)

Each state uses a fresh `juce::ScopedJuceInitialiser_GUI`, `AudioEngine` (`48000.0`, `128`), `SampleLoader` (`ManualSampleExecutor`), `ProjectState`, and `WorkspaceComponent` sized to `1280x720` followed by `resized()` and `refreshViews()`.

| Snapshot filename | Setup steps |
|-------------------|-------------|
| `01_default_workspace.png` | Default layout immediately after `resized()` / `refreshViews()`. |
| `02_play_mode_expression_hud.png` | Toggle PLAY mode (`Ctrl+t`). Ensure expression HUD is visible (via existing `WorkspaceComponent` / `ExpressionHudOverlay` API). |
| `03_piano_roll.png` | Press `g`, `p` to open `PianoRollPane`; optionally seed a sample step/note so the grid is populated. |
| `04_playlist.png` | Press `g`, `a` to open `PlaylistPane`; call `simulatePlaylistClick(0, 0)` so a clip is visible. |
| `05_help_overlay.png` | Open `HelpOverlay` via `:help` or `F1` / `g?` key routing (verify exact trigger key during apply). |
| `06_fuzzy_palette.png` | Press `/` and type `"play"` so `FuzzyPaletteOverlay` shows filtered results. |
| `07_export_progress.png` | Populate and show `workspace.exportProgressOverlay()` directly using its public API so no background export thread is needed. |

### 2. Mechanical Layout Geometry Invariants

Helper functions inside an anonymous namespace in `tests/test_ui_snapshots.cpp`:

- `checkBoundsWithinParent(const juce::Component& parent, const juce::Component& child, const char* name)`:
  - If `child.isVisible()`, assert `!child.getBounds().isEmpty()` and `parent.getLocalBounds().contains(child.getBounds())`.
- `checkDockedSiblingsNoOverlap(leeos::WorkspaceComponent& workspace)`:
  - Collect `{name, &component}` for the 7 non-overlay docked siblings:
    `transportBar()`, `statuslineBar()`, `browserPane()`, `channelRackPane()`, `pianoRollPane()`, `playlistPane()`, `mixerPane()`.
  - For every pair `(i, j)` with `i < j`, if both `isVisible()`, assert `!a.getBounds().intersects(b.getBounds())`.
- `checkImageNonBlank(const juce::Image& img)`:
  - Assert `img.isValid()`, `img.getWidth() == 1280`, `img.getHeight() == 720`.
  - Sample pixels (or scan all rows) and assert at least 2 distinct `juce::Colour` ARGB values exist.

### 3. Optional PNG Export (`LEEOS_UI_SNAPSHOT_DIR`)

- `maybeSaveSnapshot(const juce::Image& img, const std::string& filename)`:
  - Read `std::getenv("LEEOS_UI_SNAPSHOT_DIR")`.
  - If null or empty, return immediately.
  - Create directory via `std::filesystem::create_directories(dir)`.
  - Write using `juce::PNGImageFormat::writeImageToStream(img, outputStream)` and `REQUIRE(outputStream.openedOk())` / `REQUIRE(ok)`.

### 4. Real `DocumentWindow` Focus Round-Trip E2E Test

- Tagged `[ui][focus][e2e]`.
- Uses `juce::DocumentWindow` hosting a `WorkspaceComponent` (non-owning or owned `setContentNonOwned`).
- Adds to desktop (`setUsingNativeTitleBar(false)`, `setBounds(0, 0, 1280, 720)`, `setVisible(true)`, `toFront(true)`).
- Pumps `juce::MessageManager::getInstance()->runDispatchLoopUntil(50)` between window transitions.
- Shows a secondary `juce::DocumentWindow`, calls `toFront(true)`, pumps loop.
- Hides/closes secondary window, calls `mainWindow.toFront(true)` and `workspace.grabKeyboardFocus()`, pumps loop.
- Sends `Ctrl+W`, `l` via `workspace.keyPressed(...)` and asserts `workspace.router().focusedPane() == leeos::FocusedPane::Mixer`.
- Calls `engine.clearActivePlanForTeardown()` before teardown.

### 5. CI Workflow (`.github/workflows/ci.yml`)

In `jobs.linux-fast`:
- On the `Test (${{ matrix.preset }})` step, set `LEEOS_UI_SNAPSHOT_DIR` only for `default`:
  ```yaml
  env:
    ASAN_OPTIONS: detect_leaks=0
    LEEOS_UI_SNAPSHOT_DIR: ${{ matrix.preset == 'default' && format('{0}/ui-snapshots', github.workspace) || '' }}
  ```
- Add an upload step immediately after:
  ```yaml
  - name: Upload UI snapshots
    if: always() && matrix.preset == 'default'
    uses: actions/upload-artifact@v4
    with:
      name: ui-snapshots-linux-default
      path: ui-snapshots/*.png
      if-no-files-found: warn
  ```

## Reference Patterns

- `tests/test_ui_smoke.cpp:74-108`: `WorkspaceComponent` offscreen setup, `setBounds(0, 0, 1280, 720)`, `resized()`, `paintEntireComponent(g, true)`.
- `tests/test_ui_smoke.cpp:259-278`: `FuzzyPaletteOverlay` offscreen render setup.
- `tests/test_ui_smoke.cpp:290-322`: `PlaylistPane` offscreen render setup and `simulatePlaylistClick`.
- `CMakeLists.txt:369-410`: `leeos_tests` executable source list and Catch2 discovery.
- `.github/workflows/ci.yml:62-67`: `xvfb-run` + `openbox` test runner invocation.
- `.agents/references/golden-patterns.md`: Sections 6 and 7.

## Edge Cases & Early-Return Paths

- `LEEOS_UI_SNAPSHOT_DIR` unset or empty: must return early without touching the filesystem.
- `LEEOS_UI_SNAPSHOT_DIR` points to a non-existent directory: create it via `std::filesystem::create_directories`.
- Hidden docked panes (e.g. `PianoRollPane` or `PlaylistPane` not visible in default layout): skip containment/overlap checks for invisible siblings.
- `AudioEngine::clearActivePlanForTeardown()` called before teardown in tests that start playback or attach plugins/windows.
- Window manager focus timing under `xvfb` + `openbox`: pump the JUCE message loop between transitions so focus events settle.
- No RT-thread changes (`src/engine/` untouched); zero heap allocation / lock constraints remain unchanged.

## Approvals & Open Questions

1. **Expression HUD visibility in PLAY mode**: Should `02_play_mode_expression_hud.png` trigger the HUD via a public helper on `WorkspaceComponent` (if one exists) or simply enter PLAY mode (`Ctrl+t`) and send a simulated pointer/expression event if needed?
2. **Help overlay trigger**: Confirm whether `HelpOverlay` should be opened via Ex-command `:help`, keybinding (`F1` / `g?`), or directly via `workspace.helpOverlay()`.
3. **CI `if-no-files-found`**: `warn` vs `error` on `actions/upload-artifact@v4` (proposed: `warn` so unrelated test failures before snapshot tests do not mask the primary failure).
