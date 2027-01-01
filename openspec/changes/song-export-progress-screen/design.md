# Design: Song Export Progress Screen

## Overview
Move offline WAV bounce off the UI thread while preserving bit-exact determinism and keeping live playback undisturbed.

```mermaid
flowchart LR
    UI["WorkspaceComponent (UI thread)"] -->|":export path [fmt]"| PS["ProjectState::startExportAsync"]
    PS -->|"spawn worker thread"| W["Offline Export Thread"]
    W -->|"bounceEngine(engine, opts, onProgress, cancelFlag)"| OE["OfflineExporter"]
    OE -->|"atomic progress update"| PS
    UI -->|"timerCallback -> pollExport()"| PS
    UI -->|"setProgress(...)"| OV["ExportProgressOverlay"]
    OV -->|"Cancel btn / Esc"| PS
    PS -->|"cancelFlag = true"| W
    W -->|"remove partial file on cancel"| FS["Filesystem"]
```

## Components

### 1. `OfflineExporter` Progress & Cancel Seam
- Add `ExportProgress`: `framesDone`, `totalFrames`, `phase` (`Rendering` / `WritingWav`), `fraction()`.
- Add `ExportResult::cancelled` (`bool`).
- Overload / extend `bounceEngine` with optional `const std::function<void(const ExportProgress&)>& onProgress = {}` and `const std::atomic<bool>* cancelFlag = nullptr`.
- Inside the block loop:
  - Check `cancelFlag && cancelFlag->load(std::memory_order_relaxed)`; if true, return `{false, "Export cancelled", 0, true}` without writing any WAV file.
  - Call `engine.processBlock(...)`, advance `offset`, and invoke `onProgress`.
- Inside `writeStereoWav`:
  - Check `cancelFlag` periodically; if cancelled, close and delete the partial output file via `std::filesystem::remove(options.outputPath, ec)` and return `{false, "Export cancelled", 0, true}`.

### 2. `ProjectState` Async Export Lifecycle
- Keep `exportToWav(path, format, onProgress, cancelFlag)` as the core deterministic implementation so existing headless tests stay unchanged.
- Add `ExportSnapshot` struct with `active`, `cancelled`, `framesDone`, `totalFrames`, `fraction`, `outputPath`, `format`, `phase`.
- Add:
  - `bool startExportAsync(const std::string& path, ExportFormat format)`
  - `bool pollExport()` (returns `true` if export state changed / completed on this tick; updates `lastStatusMessage_`, `lastError_`, and logs result)
  - `void cancelExport()` (sets atomic cancel flag)
  - `bool isExporting() const noexcept`
  - `ExportSnapshot exportSnapshot() const`
- Output path resolution continues to use `pathsManager_.exportDir()` only when `outputPath` has no parent path, avoiding hard-coding a global directory (compatible with #35).
- In `ProjectState`'s `cmd::ExportAudio` handler: when `outputPath` is provided, call `startExportAsync` instead of blocking synchronously.
- Cleanly join any active worker thread in `~ProjectState()` (setting cancel flag first so shutdown never hangs).

### 3. `ExportProgressOverlay`
- New `juce::Component` in `src/ui/ExportProgressOverlay.{h,cpp}`, styled with `theme::*` tokens matching `PathsManagerOverlay`.
- Shows modal title `"EXPORTING AUDIO"`, output filename, progress bar, percentage, `"X / Y frames"`, phase text, and a `"CANCEL"` button.
- Clicking `"CANCEL"` invokes `callbacks_.onCancel()`.
- `WorkspaceComponent` handles `Esc` while `isExporting()` is true by calling `cancelExport()`.

### 4. Pattern Mode Decision
- `TransportMode::Pattern` branch in `exportToWav` is retained. Existing tests (`tests/test_plugin_sandbox.cpp:820`) bounce in default Pattern mode, and the new progress screen works identically for both Song and Pattern modes.
