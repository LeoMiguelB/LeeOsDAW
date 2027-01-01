# Song Export Progress Screen

## Why
`:export` currently runs `OfflineExporter::bounceEngine` synchronously on the UI thread via `ProjectState::exportToWav`. On long songs, the UI freezes with no progress feedback, no way to cancel, and no indication whether the export is still running or hung.

## What Changes
- Add a progress reporting and cooperative cancellation seam to `OfflineExporter::bounceEngine` (`ExportProgress` callback + `std::atomic<bool>* cancelFlag`).
- Add an asynchronous export lifecycle to `ProjectState` (`startExportAsync`, `pollExport`, `cancelExport`, `isExporting`, `exportProgress`) using a background `std::thread`, keeping the existing synchronous `exportToWav` for headless callers and tests.
- Add `ExportProgressOverlay` in `src/ui/` following the `PathsManagerOverlay` pattern: displays output file name, progress bar, percentage, frames rendered, and a Cancel button (`Esc` also cancels).
- Wire `ExportProgressOverlay` and `pollExport()` into `WorkspaceComponent` so `:export` starts rendering off the UI thread, redraws smoothly, stays cancellable, and closes on completion, cancellation, or error.
- Keep the `TransportMode::Pattern` branch in `exportToWav` (existing tests such as `tests/test_plugin_sandbox.cpp` rely on it); the progress screen works for both modes.

## Impact
- `src/engine/OfflineExporter.h`, `src/engine/OfflineExporter.cpp`
- `src/model/ProjectState.h`, `src/model/ProjectState.cpp`
- `src/ui/ExportProgressOverlay.h`, `src/ui/ExportProgressOverlay.cpp`
- `src/ui/WorkspaceComponent.h`, `src/ui/WorkspaceComponent.cpp`
- `CMakeLists.txt`
- `tests/test_phase3_model.cpp`, `tests/test_ui_smoke.cpp`
- `docs/wiki/`, `docs/workflows/`, `docs/index.md`, `docs/keywords.md`, `README.md`
