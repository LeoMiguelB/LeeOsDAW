# Proposal

## Why

Clipboard paste is currently broken across modal text inputs (`CommandBar` and `FuzzyPalette`): the codebase has no `juce::SystemClipboard` integration, and `handleCommandBar` lacks a `!key.ctrl` guard so pressing `Ctrl+V` inserts a literal `v` instead of pasting. In addition, choosing a sample currently requires typing raw file paths into `:load <ch> <path>` or using the flat single-directory `BrowserPane` (capped at 256 files with no subdirectory navigation, no persistent library roots, no fuzzy search, no waveform/audio preview, and no native OS file picker fallback), which breaks the keyboard-centric workflow and makes auditioning sounds slow.

## What Changes

- **OS clipboard paste and prompt line editing**: Intercept `Ctrl+V`, `Ctrl+Shift+V`, and `Shift+Insert` in `WorkspaceComponent`, sanitize pasted text (decode `file://` URIs, strip newlines/surrounding quotes, take the first line of multi-line selections, and auto-quote spaced paths when pasting into `CommandBar`), add a `!key.ctrl` guard so control shortcuts never insert literal characters, and add `Ctrl+U` (clear prompt line) and `Ctrl+W` (delete previous word) across `CommandBar`, `FuzzyPalette`, and the new `SamplePicker`.
- **Neovim-style floating Sample Picker modal (`InputMode::SamplePicker`)**: Add a Telescope-style floating picker opened via `gf`, `:pick` / `:samples`, or `:load` with no path argument, featuring a dimmed scrim, header displaying the active target channel, mode pills (`FUZZY` / `TREE`), and two `Tab`-toggleable modes:
  - **FUZZY**: Recursive multi-token fuzzy find across persistent sample library roots (`[0] All`, `[1..9]` saved roots) backed by an asynchronous background indexer, with matched-character highlight spans.
  - **TREE**: Keyboard directory browser (`j`/`k` move, `l`/`Enter` descend or load, `h`/`-` parent `..`, `0`/`$` jump start/end, `/` inline filter).
- **Preview & Inspector pane with RT-safe audition voice**: Display off-RT decoded 64-bin waveform peaks, live audition playhead cursor, and metadata (`File`, `Folder`, `Format`, `Length`, `Peak dBFS`) beside the results list, driven by a dedicated lock-free single-voice audition slot inside `AudioEngine` (`Ctrl+Space` audition everywhere, plain `Space` audition in `TREE` non-filter mode, `Ctrl+a` auto-audition toggle) that never overwrites active channel samples or disrupts transport playback.
- **Fast load actions and direct path jump**: Support `Enter` (load into target channel and close), `Ctrl+Enter` (load and stay open), `Shift+Enter` (create a new channel named from the file stem and load asynchronously), and `Ctrl+V` (jump straight to a pasted directory in `TREE` mode or highlight/load a pasted audio file path).
- **Native OS file dialog fallback**: Provide non-blocking `juce::FileChooser::launchAsync` dialogs behind an injectable `IFileDialogBackend` seam via `Ctrl+o` inside the picker, `:load!` / `:pick os`, and an OS folder chooser for `Ctrl+b` (bookmark library root).
- **Persistent sample library roots**: Persist user roots in `browser_roots.json` (shared between `SamplePicker` and `BrowserPane`), managed via `Ctrl+b` and `:roots [add <dir>|rm <index>|list]`.

## Capabilities

### New Capabilities

_(None — extends existing workspace, audio engine, and channel rack capabilities.)_

### Modified Capabilities

- `vim-workspace`: Add OS clipboard paste with path sanitization and prompt line editing (`Ctrl+U`, `Ctrl+W`, `!key.ctrl`), the floating Neovim-style `SamplePicker` modal (`FUZZY` and `TREE` modes, multi-token highlight matching, root scope chips, direct path paste, `Enter`/`Ctrl+Enter`/`Shift+Enter` load actions), native OS file/folder dialog fallback (`Ctrl+o`, `:load!`, `:pick os`), and persistent sample library roots (`browser_roots.json`, `:roots`).
- `audio-engine`: Add a dedicated lock-free real-time sample audition voice (`AudioCommandType::AuditionSample`, `StopAudition`) with 2 ms anti-click fade-out, `TrashQ` pointer reclamation, and `EngineTelemetry::auditionProgress` atomic reporting without affecting channel state or transport playback.
- `channel-rack`: Add `SampleData::bitsPerSample` metadata, off-RT preview decoding (`SamplePreviewInfo` with 64-bin waveform peaks and peak dBFS) with monotonic request-ID cancellation of stale previews, and load-as-new-channel creation named from the audio file stem.

## Impact

- **Engine (`src/engine/`)**: `AudioTypes.h`, `SampleData.h`, `EngineTelemetry.h`, `SampleLoader.h/.cpp`, `AudioEngine.h/.cpp` (and `CMakeLists.txt` if new TUs are added).
- **Model (`src/model/`)**: `ProjectCommand.h`, `FuzzyPalette.h/.cpp`, new `SampleLibraryIndex.h/.cpp`, new `SamplePickerModel.h/.cpp`, `CommandParser.cpp`, `ModalInputRouter.h/.cpp`, `ProjectState.h/.cpp`.
- **UI (`src/ui/`)**: New `IFileDialogBackend.h/.cpp`, new `SamplePickerOverlay.h/.cpp`, `WorkspaceComponent.h/.cpp`, `BrowserPane.h/.cpp`, `StatuslineBar.cpp`, `Theme.h`, `src/main.cpp`.
- **Tests (`tests/`)**: `test_vim_router.cpp`, `test_fuzzy_palette.cpp`, `test_clock_and_sampler.cpp`, `test_engine_and_state.cpp`, `test_ui_smoke.cpp`, plus new `test_sample_picker.cpp` covering pure C++20 indexer, picker state machine, clipboard sanitizer, audition voice, and mock OS dialog flows.
- **Docs (`docs/wiki/`, `README.md`)**: Update `Modes-and-Keybindings.md`, `Ex-Commands-Reference.md`, `Home.md`, and `README.md` with Mermaid diagrams only (no ASCII art).
- **Dependencies**: Zero new third-party dependencies — uses existing JUCE `juce_gui_basics` (`SystemClipboard`, `FileChooser`), `juce_audio_formats`, and standard C++20 `<filesystem>`.
