# Design

## Context

See [proposal.md](proposal.md) for motivation and user-facing scope. Key codebase facts shaping this design:

- `WorkspaceComponent::keyPressed` maps `Ctrl+V` to `KeyInput{ch='v', ctrl=true}`, and `ModalInputRouter::handleCommandBar` appends any printable `key.ch` without checking `!key.ctrl`. There is no `juce::SystemClipboard` call in `src/`.
- `FuzzyMatcher::score` (`src/model/FuzzyPalette.h/.cpp`) already provides zero-allocation optimal subsequence DP alignment over candidates up to 256 bytes (with greedy fallback above 256 bytes), but does not yet return matched character indices or support multi-token space-separated queries.
- `SampleLoader` (`src/engine/SampleLoader.h/.cpp`) already accepts an injectable `ISampleDecodeExecutor` (`ThreadPoolSampleExecutor` in production, `ManualSampleExecutor` in tests) and decodes via `juce::AudioFormatManager`.
- `AudioEngine` (`src/engine/AudioEngine.h/.cpp`) already exchanges commands and retired pointers strictly via lock-free SPSC queues (`commandQueue_`, `trashQueue_`) and publishes lock-free atomics in `EngineTelemetry`.
- `BrowserPane` (`src/ui/BrowserPane.cpp`) performs a flat single-directory scan capped at 256 entries and does not share persisted roots.
- JUCE `8.0.18` `juce_gui_basics` already bundles `juce::SystemClipboard` and `juce::FileChooser::launchAsync` (XDG Desktop Portal / GTK on Linux, Win32 Common Dialog on Windows).

## Goals / Non-Goals

**Goals:**
- Keep all clipboard sanitization, fuzzy multi-token matching/highlighting, recursive sample indexing, picker state machine, and preview waveform math in pure C++20 modules testable without X11, audio hardware, or OS dialogs.
- Guarantee zero real-time heap allocations, locks, or disk I/O for sample audition under `RtAllocGuard` and Clang `RADSan`.
- Keep zero new external dependencies by reusing JUCE `SystemClipboard`, `FileChooser`, and `AudioFormatManager`.
- Preserve full determinism across Phase 1–3 golden null tests (`< 1e-6f`).

**Non-Goals:**
- Adding third-party file dialog libraries (`nativefiledialog-extended`, `tinyfiledialogs`) or embedding external terminal file managers (`yazi`, `lf`).
- Drag-and-drop from external OS file managers into the DAW window.
- Recursive indexing of entire `/` or unbounded network mounts (indexing enforces a generous safety cap and skips hidden/symlink loops).
- Persistent SQLite database or file-watcher daemon; an on-demand/startup background rescan writing an in-memory index plus lightweight `browser_roots.json` keeps complexity minimal.

## Architecture

```mermaid
flowchart LR
    subgraph UI["UI / OS Boundary (juce_gui_basics)"]
        WC["WorkspaceComponent"]
        SPO["SamplePickerOverlay"]
        BP["BrowserPane"]
        FDB["IFileDialogBackend / JuceFileDialogBackend"]
        CB["juce::SystemClipboard"]
    end

    subgraph Model["Pure C++20 Model (leeos_engine)"]
        MIR["ModalInputRouter + sanitizeClipboardText"]
        SPM["SamplePickerModel"]
        SLI["SampleLibraryIndex (ISampleIndexExecutor)"]
        FM["FuzzyMatcher::scoreWithPositions"]
        PS["ProjectState (browser_roots.json, previewReqId)"]
    end

    subgraph Engine["RT Audio & Async Decode (leeos_engine)"]
        SL["SampleLoader (ISampleDecodeExecutor)"]
        AE["AudioEngine (AuditionVoice + 2ms fade)"]
        TQ["TrashQ (SpscQueue<RetiredPtr>)"]
        ET["EngineTelemetry::auditionProgress"]
    end

    CB -->|"Ctrl+V / Shift+Insert"| WC
    WC -->|"KeyInput / pasteText"| MIR
    MIR -->|"SamplePicker / Ex commands"| PS
    WC -->|"Ctrl+o / :load! / Ctrl+b"| FDB
    FDB -->|"async file/dir path"| WC
    PS -->|"roots & index refresh"| SLI
    SLI --> SPM
    FM --> SPM
    SPM --> SPO
    PS --> BP
    PS -->|"loadPreviewAsync(reqId, path)"| SL
    SL -->|"SamplePreviewInfo + SampleData"| PS
    PS -->|"AuditionSample / StopAudition"| AE
    AE -->|"retired SampleData*"| TQ
    TQ -->|"reapTrashQueue()"| PS
    AE -->|"atomic float [0..1] or -1"| ET
    ET --> SPO
```

## Decisions

1. **Multi-token `Space` vs. `Ctrl+Space` audition binding**
   - *Decision*: In `FUZZY` mode, plain `Space` appends a literal space to the prompt so multi-token queries like `"snare tight"` work naturally. `Ctrl+Space` triggers audition in every picker mode (`FUZZY` and `TREE`). Plain `Space` also triggers audition in `TREE` mode when inline `/` filter is inactive.
   - *Alternative considered*: Plain `Space` always auditions. Rejected because it blocks typing multi-word queries in `FUZZY` mode.

2. **Dedicated RT audition voice with `TrashQ` reclamation**
   - *Decision*: Add `AudioCommandType::AuditionSample` (`ptrValue = const SampleData*`) and `AudioCommandType::StopAudition` in `AudioTypes.h`, handled inside `AudioEngine` by a tiny fixed struct (`const SampleData*`, `double framePos`, `bool fadingOut`, `float fadeGain`, `float fadeStep` for 2 ms ramp at `sampleRate_`). `ProjectState` owns the `std::shared_ptr<const SampleData>` in `liveAuditionSamples_` (keyed by raw pointer, mirroring `liveSamples_`) and only erases it after `AudioEngine` pushes `RetiredKind::SampleDataPtr` back through `trashQueue_` and `reapTrashQueue()` pops it.
   - *Alternative considered*: Triggering audition on the focused Channel Rack channel. Rejected because it would clobber the user's loaded drum sample or fail when a synth plugin is hosted on that channel.
   - *Note*: When replacing an active audition voice, hold one `pendingAuditionSample_` pointer while the current voice fades out over 2 ms, then swap to `pendingAuditionSample_` and push the old pointer to `trashQueue_` with zero allocations. Wait — if a third audition arrives during those 2 ms, immediately push the unplayed `pendingAuditionSample_` to `trashQueue_` so zero pointers leak!

3. **Multi-token fuzzy scoring with highlighted character positions**
   - *Decision*: Extend `FuzzyMatcher` with `scoreWithPositions(std::string_view query, std::string_view candidate)` returning `std::optional<FuzzyMatchDetail>` (`score` + sorted `std::vector<uint16_t>` match positions), plus a `scoreMultiToken(std::string_view query, std::string_view candidate)` helper that splits on ASCII whitespace, requires every token to match `candidate`, sums token scores, and unions match positions. Single-token `FuzzyMatcher::score(...)` keeps its exact zero-allocation DP behavior for existing callers.
   - *Alternative considered*: Substring-only filter. Rejected because Neovim Telescope-style fuzzy matching (`snr tgh` -> `Snare_Tight_03.wav`) is core to fast sample picking.

4. **JUCE `FileChooser::launchAsync` behind `IFileDialogBackend`**
   - *Decision*: Wrap `juce::FileChooser` in `JuceFileDialogBackend` implementing `IFileDialogBackend` (`openAudioFile`, `openDirectory`, `isActive`). Store the `std::unique_ptr<juce::FileChooser>` alive until the async callback completes (JUCE requires lifetime retention for `launchAsync`).
   - *Alternative considered*: Adding `nativefiledialog-extended` or `tinyfiledialogs`. Rejected because JUCE `juce_gui_basics` already wraps XDG Desktop Portal / GTK on Linux and Win32 Common Dialog on Windows with zero extra dependencies or build complexity.

5. **Pure C++20 `SampleLibraryIndex` and `SamplePickerModel`**
   - *Decision*: Isolate recursive directory scanning (`.wav`, `.flac`, `.aiff`, `.aif`, `.ogg`, case-insensitive, cycle-safe symlink handling via canonical visited set, capped at `20,000` files) inside `SampleLibraryIndex` with an injectable `ISampleIndexExecutor` (`ThreadSampleIndexExecutor` for runtime, `ManualSampleIndexExecutor` for deterministic tests). `SamplePickerModel` owns `PickerMode` (`Fuzzy`/`Tree`), `fuzzyQuery_`, `treeFilter_`, `treeFilterActive_`, `currentDir_`, `activeRootIndex_` (`0` = All, `1..9` = saved root), `selectedIndex_`, `scrollOffset_`, `autoAudition_`, `visibleEntries()`, and `applyPathJump()`.
   - *Persistence*: Save roots in `browser_roots.json` (JSON array of strings) under `configDir` via an injectable `rootsFilePath_` on `ProjectState` so unit tests use a temp directory.

6. **Clipboard sanitization pipeline**
   - *Decision*: Pure C++20 helper `sanitizeClipboardText(std::string_view raw, bool quoteIfSpaces)` handles CRLF/LF truncation (first non-empty line), trimming, `file://` / `file://localhost/` prefix stripping + `%XX` percent-decoding, matching surrounding quote stripping, and optional double-quoting when spaces are present (enabled for `CommandBar`, disabled for `FuzzyPalette` and `SamplePicker` direct path jump). `WorkspaceComponent` reads `juce::SystemClipboard::getTextFromClipboard()` (via an injectable `std::function<std::string()>` seam for headless UI tests) and calls `ModalInputRouter::pasteText(...)`.

7. **Preview waveform decoding with monotonic cancellation**
   - *Decision*: Add `SampleData::bitsPerSample` (populated from `reader->bitsPerSample`), `SamplePreviewInfo` (64 normalized peak bins in `[0.0f, 1.0f]`, `peakDbFs`, `sampleRate`, `bitsPerSample`, `numChannels`, `numFrames`, `durationSeconds`), and `SampleLoader::loadPreviewAsync(uint64_t requestId, const std::string& path)` returning `SamplePreviewResult` (metadata + `std::shared_ptr<const SampleData>` capped or full for audition; reuses `ISampleDecodeExecutor`). `ProjectState` tracks `latestPreviewRequestId_` and discards any completed preview whose `requestId != latestPreviewRequestId_`.

## Testability Seams & Verification Strategy

- **Unit tests (headless, no X11, no audio hardware)**:
  - `sanitizeClipboardText` & `ModalInputRouter::pasteText` (`file://%20`, multi-line, spaced auto-quote, `!key.ctrl`, `Ctrl+U`, `Ctrl+W`).
  - `FuzzyMatcher::scoreWithPositions` & `scoreMultiToken` (exact positions, multi-token AND semantics, non-match rejection).
  - `SampleLibraryIndex` with `ManualSampleIndexExecutor` (nested temp dirs, extension filtering, deduplication, symlink loop guard).
  - `SamplePickerModel` (mode toggle `Tab`, root scope `Ctrl-0..9`, `TREE` navigation `h/j/k/l/-/0/$`, inline `/` filter + `Esc` clear-before-close, `applyPathJump` for file vs directory).
  - `SampleLoader::loadPreviewAsync` with `ManualSampleExecutor` (64 waveform bins, `bitsPerSample`, `peakDbFs`, stale `requestId` discard).
  - `CommandParser` (`:pick`, `:pick os`, `:samples`, `:load` 0/1/2 args, `:load!`, `:roots [add|rm|list]`).
- **Integration & RT-safety tests**:
  - `AudioEngine` audition voice under `RtAllocGuard` (start, replace while sounding, 2 ms fade-out continuity without clicks, `StopAudition`, `TrashQ` reclamation with zero leaks, `EngineTelemetry::auditionProgress` progression and reset, independence from Channel Rack slots and transport).
  - `ProjectState` persistent `browser_roots.json` round-trip (temp path), `Shift+Enter` load-as-new-channel named from file stem, stale preview discard.
- **UI smoke tests (offscreen `1280x720`, no real X11 windows)**:
  - `WorkspaceComponent` with injected fake clipboard reader and `MockFileDialogBackend`: `Ctrl+V` in `CommandBar`/`FuzzyPalette`/`SamplePicker`, `gf` open, `Tab` switch, `Ctrl+o` mock OS dialog load and cancel, `Ctrl+b` mock OS folder add root, offscreen paint of `SamplePickerOverlay` in both `FUZZY` and `TREE` modes (including waveform preview and playhead line).
- **Headless system soak & deterministic golden regressions**:
  - Run full 4-preset CMake matrix (`default`, `radsan`, `asan-ubsan`, `tsan`), verifying Phase 1–3 golden null tests remain `< 1e-6f`, existing soak tests pass, and zero RT violations, data races, leaks, or UB occur in new code.

## Risks / Trade-offs

- **Large sample libraries causing slow startup indexing** → Run indexing asynchronously on `ThreadSampleIndexExecutor`, enforce a `20,000`-file cap with canonical visited-directory tracking to prevent symlink loops, and report indexed count in the picker status bar.
- **Rapid scrolling triggering excessive disk reads and audition memory churn** → Track monotonic `previewRequestId_` so stale completions are discarded immediately; audition pointer lifetime stays tied to `TrashQ` reclamation so memory is bounded and RT-safe.
- **OS `FileChooser` blocking or losing focus on Linux tiling WMs** → Always use `launchAsync` (never synchronous `browseForFileToOpen`), retain `juce::FileChooser` ownership until callback fires, and call `grabKeyboardFocus()` in the callback after restoring `Normal` mode.
- **Multi-token `Space` vs. audition muscle memory** → Make `Ctrl+Space` universal audition everywhere in the picker, display `Space` audition only in `TREE` non-filter mode, and clearly show the active key hint in the modal footer.
- **Pre-existing `libX11` LSan report in Test #45 (`[readouts][editor]`)** → Keep all new `SamplePickerOverlay` smoke tests offscreen without real X11 windows so they pass cleanly under `detect_leaks=1`.
