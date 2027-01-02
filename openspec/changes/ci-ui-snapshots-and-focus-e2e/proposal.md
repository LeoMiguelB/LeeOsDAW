# Proposal: CI UI Screenshot Artifacts, Layout Geometry Invariants, and Real Window Focus E2E Tests

- **Ticket:** #58
- **Change:** `ci-ui-snapshots-and-focus-e2e`
- **Base branch:** `origin/main`

## Why

Existing UI tests in `tests/test_ui_smoke.cpp` verify offscreen rendering (`img.isValid()`) and model/router state transitions, but they do not:

1. Produce inspectable screenshots in CI to catch visual regressions across key `WorkspaceComponent` states and overlays.
2. Mechanically assert layout geometry invariants (child bounds inside parent, non-overlay docked siblings do not overlap, rendered images are non-blank).
3. Exercise a real `juce::DocumentWindow` focus round-trip under `xvfb` + `openbox` to verify OS-level keyboard focus handoff and restoration.

## What Changes

1. Add a dedicated headless UI snapshot and geometry invariant test suite at `tests/test_ui_snapshots.cpp` rendering key `WorkspaceComponent` states at `1280x720` via `paintEntireComponent(g, true)`:
   - Default workspace (Channel Rack + Mixer + Transport + Statusline)
   - PLAY mode with 2D expression HUD (`ExpressionHudOverlay`)
   - Piano Roll open
   - Playlist open
   - Help overlay (`HelpOverlay`)
   - Fuzzy Palette overlay (`FuzzyPaletteOverlay`)
   - Export Progress overlay (`ExportProgressOverlay`)
2. Assert mechanical layout geometry invariants on each rendered state:
   - Every visible child pane/bar bounds lie within `WorkspaceComponent` local bounds (`0, 0, 1280, 720`).
   - Non-overlay docked siblings (`TransportBar`, `StatuslineBar`, `BrowserPane`, `ChannelRackPane`, `PianoRollPane`, `PlaylistPane`, `MixerPane`) do not overlap each other when visible.
   - Rendered `juce::Image` is non-blank (contains more than one distinct pixel color / non-zero variance).
3. Support optional PNG export controlled by the `LEEOS_UI_SNAPSHOT_DIR` environment variable using `juce::PNGImageFormat`. When unset or empty, tests still run all geometry and non-blank assertions without writing files.
4. Add a real `juce::DocumentWindow` focus round-trip E2E test under `xvfb` + `openbox` verifying that creating a native window hosting `WorkspaceComponent`, transferring focus away (to a secondary `DocumentWindow`), and restoring focus back to the main window preserves keyboard input routing.
5. Update `.github/workflows/ci.yml` (`default` preset only) to set `LEEOS_UI_SNAPSHOT_DIR` and upload `ui-snapshots/*.png` via `actions/upload-artifact@v4` (even on failure, using `if: always()`).
6. Register `tests/test_ui_snapshots.cpp` in `CMakeLists.txt` under `leeos_tests`.
7. Update `.agents/references/golden-patterns.md` to cite `tests/test_ui_snapshots.cpp` as the exemplar for UI snapshot, layout geometry invariant, and window focus E2E tests.

## Non-Goals

- Pixel-exact golden image diffing against committed PNG baselines (too brittle across font/FreeType versions).
- Changing production UI rendering, layout, or theme code.
- Adding snapshot artifact uploads to `asan-ubsan`, `tsan`, or `radsan` CI jobs.
- Modifying user-facing documentation (`docs/wiki/`, `docs/index.md`, `docs/keywords.md`, `docs/workflows/`, `README.md`), because no user-facing DAW behavior, keybinding, Ex-command, or workflow changes.
