# Delta Specification: UI Testing & CI Artifacts

## ADDED Requirements

### Requirement: Headless UI Snapshot Rendering
The test suite SHALL provide `tests/test_ui_snapshots.cpp` registered in `leeos_tests`, rendering `WorkspaceComponent` at `1280x720` via `paintEntireComponent(g, true)` for at least the following seven states:
- Default workspace
- PLAY mode with 2D expression HUD visible
- Piano Roll visible
- Playlist visible
- Help overlay visible
- Fuzzy Palette overlay visible
- Export Progress overlay visible

#### Scenario: Snapshot test runs without `LEEOS_UI_SNAPSHOT_DIR`
- **WHEN** `LEEOS_UI_SNAPSHOT_DIR` is unset or empty
- **THEN** all seven states render offscreen, all geometry and non-blank assertions execute, and no PNG files are written.

#### Scenario: Snapshot test exports PNGs when `LEEOS_UI_SNAPSHOT_DIR` is set
- **WHEN** `LEEOS_UI_SNAPSHOT_DIR` points to a writable directory path
- **THEN** the directory is created if missing and each rendered state is written as `<name>.png` using `juce::PNGImageFormat`.

### Requirement: Mechanical Layout Geometry Invariants
For every rendered snapshot state, the test suite SHALL assert:
1. Bounds containment: every visible docked pane/bar has non-empty bounds contained within `WorkspaceComponent::getLocalBounds()`.
2. Docked sibling non-overlap: no pair of visible non-overlay docked siblings (`TransportBar`, `StatuslineBar`, `BrowserPane`, `ChannelRackPane`, `PianoRollPane`, `PlaylistPane`, `MixerPane`) intersects with positive area.
3. Non-blank image: the rendered `juce::Image` is valid and contains more than one distinct ARGB pixel value.

#### Scenario: Docked panes respect workspace boundaries and do not overlap
- **WHEN** `WorkspaceComponent` is laid out at `1280x720` with any combination of docked panes visible
- **THEN** every visible docked sibling stays inside `[0, 0, 1280, 720]` and pairwise `a.intersects(b)` is false.

### Requirement: Real Window Focus Round-Trip E2E Test
The test suite SHALL include a Catch2 test tagged `[ui][focus][e2e]` that creates real `juce::DocumentWindow` instances under `xvfb` + `openbox`, pumps the JUCE message loop, moves window focus away to a secondary window and back to the main window, and verifies keyboard routing to `WorkspaceComponent` still works after focus restoration.

#### Scenario: Main window regains keyboard focus after secondary window
- **WHEN** a secondary `DocumentWindow` is shown and focused, then hidden/closed and focus returns to the main `DocumentWindow`
- **THEN** dispatching a Vim key event (`Ctrl+W`, `l`) through `WorkspaceComponent` updates `router().focusedPane()` to `FocusedPane::Mixer`.

### Requirement: CI Snapshot Artifact Upload (`default` preset only)
`.github/workflows/ci.yml` SHALL configure the `default` preset matrix job only to set `LEEOS_UI_SNAPSHOT_DIR` and upload `ui-snapshots/*.png` using `actions/upload-artifact@v4`.

#### Scenario: CI `default` preset uploads UI snapshots
- **WHEN** the `Linux (default)` CI job executes tests
- **THEN** `LEEOS_UI_SNAPSHOT_DIR` is set to `${{ github.workspace }}/ui-snapshots` and `ui-snapshots/*.png` is uploaded with `actions/upload-artifact@v4` under `if: always()`.
