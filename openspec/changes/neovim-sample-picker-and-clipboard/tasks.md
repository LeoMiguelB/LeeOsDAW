# Tasks

## 1. Clipboard Paste & Prompt Line Editing

- [x] 1.1 Add pure C++20 `sanitizeClipboardText(std::string_view raw, bool quoteIfSpaces)` and `ModalInputRouter::pasteText(std::string_view text)` in `src/model/ModalInputRouter.h/.cpp` (handling CRLF/LF first-line truncation, `file://` / `file://localhost/` URI decoding with `%XX`, matching quote stripping, and auto-quoting spaced paths in `CommandBar`), add `!key.ctrl` guards so unhandled control chords never append literal characters, and implement `Ctrl+U` (clear prompt) and `Ctrl+W` (delete previous word) in `CommandBar` and `FuzzyPalette`; verify with unit tests in `tests/test_vim_router.cpp`.
- [x] 1.2 Wire `Ctrl+V`, `Ctrl+Shift+V`, and `Shift+Insert` in `src/ui/WorkspaceComponent.h/.cpp` through an injectable clipboard reader callback (defaulting to `juce::SystemClipboard::getTextFromClipboard()`) into `ModalInputRouter::pasteText(...)`; verify with offscreen smoke tests using a fake clipboard reader in `tests/test_ui_smoke.cpp`.

## 2. RT-Safe Sample Audition Voice & Preview Metadata

- [x] 2.1 Add `bitsPerSample` to `src/engine/SampleData.h`, add `SamplePreviewInfo` (64 normalized peak bins, `peakDbFs`, sample rate, bit depth, channels, frames, duration), `SamplePreviewResult`, and `SampleLoader::loadPreviewAsync(uint64_t requestId, const std::string& path)` + `drainCompletedPreviews()` in `src/engine/SampleLoader.h/.cpp` (reusing `ISampleDecodeExecutor`); verify metadata accuracy, 64-bin waveform scaling, and missing/invalid file errors via `ManualSampleExecutor` in `tests/test_clock_and_sampler.cpp`.
- [x] 2.2 Add `AudioCommandType::AuditionSample` and `StopAudition` in `src/engine/AudioTypes.h`, `EngineTelemetry::auditionProgress` (`std::atomic<float>`, `-1.0f` when idle) in `src/engine/EngineTelemetry.h`, and a lock-free single audition voice with 2 ms anti-click fade-out, single-slot pending swap, and `TrashQ` reclamation of retired `SampleData*` in `src/engine/AudioEngine.h/.cpp`; verify zero RT allocations under `RtAllocGuard`, click-free replace/stop ramping, `auditionProgress` progression/reset, and independence from channel slots and transport in `tests/test_engine_and_state.cpp`.

## 3. Fuzzy Match Positions, Multi-Token Scoring & Async Sample Indexer

- [x] 3.1 Extend `src/model/FuzzyPalette.h/.cpp` with `FuzzyMatcher::scoreWithPositions` (sorted match index vector) and `FuzzyMatcher::scoreMultiToken` (whitespace-split AND matching with summed scores and merged positions), preserving zero-allocation `FuzzyMatcher::score`; verify exact positions, multi-token ranking, and non-match rejection in `tests/test_fuzzy_palette.cpp`.
- [x] 3.2 Create pure C++20 `src/model/SampleLibraryIndex.h/.cpp` (added to `leeos_engine` in `CMakeLists.txt`) with `ISampleIndexExecutor` (`ThreadSampleIndexExecutor` and `ManualSampleIndexExecutor`), recursive audio-file discovery (`.wav/.flac/.aiff/.aif/.ogg`), cycle-safe canonical directory tracking, and a `20,000`-file cap; verify nested scanning, extension filtering, deduplication, and symlink loop protection in `tests/test_sample_picker.cpp`.

## 4. Sample Picker Model, Commands & ProjectState Wiring

- [x] 4.1 Create pure C++20 `src/model/SamplePickerModel.h/.cpp` (added to `leeos_engine` in `CMakeLists.txt`) managing `PickerMode` (`Fuzzy`/`Tree`), root scope (`[0] All`, `[1..9]`), multi-token fuzzy query, tree directory listing (`..`, folders, audio files), inline `/` filter, selection/scroll window, `autoAudition_`, and `applyPathJump(std::string_view path)`; verify mode toggle, `h/j/k/l/-/0/$`, inline filter + `Esc` clear-before-close, root scoping, and file/dir path jump in `tests/test_sample_picker.cpp`.
- [x] 4.2 Add `InputMode::SamplePicker` and picker commands (`OpenSamplePicker`, `OpenFileDialog`, `AddLibraryRoot`, `RemoveLibraryRoot`, `ListLibraryRoots`, `AuditionSample`, `StopAudition`, `LoadSampleNewChannel`) in `src/model/ProjectCommand.h`, extend `src/model/CommandParser.cpp` (`:pick` / `:samples`, `:pick os`, `:load` 0/1/2 args, `:load!` / `:load <ch>!`, `:roots [add <dir>|rm <index>|list]`), and wire `gf`, `Tab`, `Space` (Tree non-filter audition / Fuzzy literal space), `Ctrl+Space` (universal audition), `Ctrl+a`, `Ctrl+j/k`/`Ctrl+n/p`, `Ctrl+0..9`, `Ctrl+b`, `Ctrl+o`, `Ctrl+v`, `Enter`/`Ctrl+Enter`/`Shift+Enter` in `src/model/ModalInputRouter.h/.cpp`; verify parser and router keybindings (plus 100k-keystroke fuzz stability) in `tests/test_vim_router.cpp` and `tests/test_sample_picker.cpp`.
- [x] 4.3 Add injectable `rootsFilePath_` persistence (`browser_roots.json`), `SampleLibraryIndex` ownership, `latestPreviewRequestId_` stale-decode cancellation, `liveAuditionSamples_` `TrashQ` reclamation, and `LoadSampleNewChannel` (channel named from file stem) to `src/model/ProjectState.h/.cpp`; verify root JSON round-trip, stale preview discard, audition reclamation, and new-channel loading in `tests/test_engine_and_state.cpp`.

## 5. Floating SamplePickerOverlay, Native OS Dialog & Workspace Wiring

- [x] 5.1 Create `src/ui/IFileDialogBackend.h/.cpp` defining `IFileDialogBackend` (`openAudioFile`, `openDirectory`, `isActive`) and `JuceFileDialogBackend` wrapping non-blocking `juce::FileChooser::launchAsync` (retaining chooser ownership until callback fires, added to `leeos_daw` in `CMakeLists.txt`), plus `MockFileDialogBackend` test coverage in `tests/test_ui_smoke.cpp`.
- [x] 5.2 Create `src/ui/SamplePickerOverlay.h/.cpp` (added to `leeos_daw` in `CMakeLists.txt`) rendering the dimmed scrim, Neovim-style modal header (`SAMPLE PICKER`, target channel chip, `FUZZY`/`TREE` pills, clickable `Ctrl-o OS Dialog` button), prompt bar, scope/count badge, fuzzy-highlighted rows or tree breadcrumb list, clickable `[0] All` / `[1..9]` root bookmarks bar, right-hand preview pane (64-bin waveform + live `auditionProgress` playhead, metadata grid, action hints), and footer keybind hints; wire `SamplePickerOverlay`, `IFileDialogBackend`, `StatuslineBar` (`PICKER` badge), shared roots in `BrowserPane`, and `src/main.cpp` `browser_roots.json` path; verify offscreen `1280x720` rendering, `gf` open, `Tab` mode switch, `Ctrl+o` mock OS file load & cancel, `Ctrl+b` mock folder add root, and zero X11 windows in `tests/test_ui_smoke.cpp`.

## 6. Wiki Documentation & Full Sanitizer Verification

- [x] 6.1 Update `docs/wiki/Modes-and-Keybindings.md`, `docs/wiki/Ex-Commands-Reference.md`, `docs/wiki/Home.md`, and `README.md` with Mermaid diagrams only (zero ASCII art) documenting clipboard paste (`Ctrl+V` / `Ctrl+Shift+V` / `Shift+Insert`, `Ctrl+U`, `Ctrl+W`), the Neovim-style Sample Picker (`gf`, `Tab`, `Ctrl+Space` vs `Space`, `Ctrl+a`, `Ctrl+0..9`, `Ctrl+b`, `Enter`/`Ctrl+Enter`/`Shift+Enter`), native OS dialog fallback (`Ctrl+o`, `:load!`, `:pick os`), and `:roots`; verify all markdown links resolve cleanly.
- [x] 6.2 Build and pass all four CMake presets (`default`, `radsan`, `asan-ubsan`, `tsan`), confirming Phase 1–3 golden null tests remain `< 1e-6f`, soak tests pass, and zero RT violations, data races, leaks, or UB occur in new code.

## Workflow follow-up

- Sync delta specs and archive `neovim-sample-picker-and-clipboard` once implementation and verification pass.
