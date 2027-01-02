# Tasks: CI UI Screenshot Artifacts, Layout Geometry Invariants, and Real Window Focus E2E Tests

## 1. Snapshot & Focus E2E Test Suite
- [x] 1.1 Create `tests/test_ui_snapshots.cpp` with helpers for `checkBoundsWithinParent`, `checkDockedSiblingsNoOverlap`, `checkImageNonBlank`, and `maybeSaveSnapshot` (`LEEOS_UI_SNAPSHOT_DIR` + `juce::PNGImageFormat`).
- [x] 1.2 Add Catch2 snapshot test cases covering all 7 `WorkspaceComponent` states at `1280x720`: default workspace, PLAY mode with 2D expression HUD, Piano Roll, Playlist, Help overlay, Fuzzy Palette, and Export Progress overlay.
- [x] 1.3 Add Catch2 `[ui][focus][e2e]` test exercising a real `juce::DocumentWindow` focus round-trip under `xvfb` + `openbox` and verifying `Ctrl+W`, `l` routes to `FocusedPane::Mixer`.
- [x] 1.4 Register `tests/test_ui_snapshots.cpp` in `CMakeLists.txt` under `leeos_tests`.

## 2. CI Artifact Upload
- [x] 2.1 Update `.github/workflows/ci.yml` (`linux-fast`, `default` preset only) to set `LEEOS_UI_SNAPSHOT_DIR` to `${{ github.workspace }}/ui-snapshots` during the test step.
- [x] 2.2 Add `actions/upload-artifact@v4` step (`if: always() && matrix.preset == 'default'`) uploading `ui-snapshots/*.png` as `ui-snapshots-linux-default` with `if-no-files-found: warn`.

## 3. Golden Patterns & Documentation Audit
- [x] 3.1 Update `.agents/references/golden-patterns.md` to cite `tests/test_ui_snapshots.cpp` as a UI snapshot / geometry invariant / window focus E2E exemplar.
- [x] 3.2 Verify documentation targets: `docs/wiki/` (N/A), `docs/index.md` (N/A), `docs/keywords.md` (N/A), `docs/workflows/` (N/A), `README.md` (N/A) — test/CI-only change with no user-facing DAW behavior changes.

## 4. Verification
- [x] 4.1 Do NOT build or run tests locally. Open PR after approval and verify CI `Linux (default)` runs `tests/test_ui_snapshots.cpp` and uploads `ui-snapshots-linux-default`.
