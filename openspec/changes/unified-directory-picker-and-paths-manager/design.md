# Design: Unified Directory Picker & Paths Manager

## Context

See `proposal.md` for motivation. Today:
- `SamplePickerModel` (`src/model/SamplePickerModel.h/.cpp`) supports `SamplePickerTargetKind::Channel` and `Playlist` in `Fuzzy` and `Tree` modes, rendered by `SamplePickerOverlay`.
- `ProjectState` persists only `libraryRoots_` to `browser_roots.json` via `setLibraryRootsFilePath`, while `src/main.cpp` hardcodes `PluginCatalog::defaultLinuxSearchPaths()` in `pluginScanCallback_`.
- `cmd::ToggleRecording` computes `recordings` relative to `currentProjectPath_` or `temp_directory_path()`, and `WorkspaceComponent::launchOsExportWavDialog` falls back to `currentProjectPath_` or `browserDirectory_`.
- `:roots add` (no args) bypasses the in-app picker and jumps straight to `IFileDialogBackend::openDirectory`.

All new logic must remain pure C++20, hardware/display-server independent, RT-safe (zero heap allocation or mutex locking on the audio thread), and verified across unit, integration, offscreen UI smoke tests (zero X11 windows), and all 4 CMake sanitizer presets (`default`, `radsan`, `asan-ubsan`, `tsan`).

## Goals / Non-Goals

**Goals:**
- Provide a single, consistent Neovim-style Tree Directory Picker (`DirectorySelect` mode) with `Ctrl-o` OS folder dialog fallback across all 6 folder-selection sites.
- Consolidate Plugin Paths, Sample Roots, Recordings Directory, and Export Directory into one persistent `~/.config/LeeOsDAW/paths.json` backed by a pure C++20 `PathsManagerModel`.
- Migrate legacy `browser_roots.json` transparently on first load without breaking existing tests or losing user roots.
- Provide a keyboard-first, mouse-parity 3-tab floating `PathsManagerOverlay` (`InputMode::PathsManager`) accessible from `:paths`, `:pluginpaths`, `/` Palette, and `BrowserPane`.

**Non-Goals:**
- Watching plugin directories live with `inotify`/filesystem watchers (scans remain explicit via `:scan` / `:scan!` / Paths Manager `s`/`S`).
- Moving or copying existing recordings or exported WAVs when the user changes default directories.
- Editing plugin parameter presets or audio device settings inside the Paths Manager.

## Architecture Overview

```mermaid
flowchart TD
    UI_Triggers["Triggers: :paths, :pluginpaths, :scan!, :browser!, :roots add, Browser Paths btn, / Palette, Picker Ctrl-b"]
    Router["ModalInputRouter (InputMode::PathsManager / SamplePicker)"]
    PMOverlay["PathsManagerOverlay (3 Tabs + Blacklist View)"]
    SPOverlay["SamplePickerOverlay (Fuzzy/Tree + DirectorySelect Mode)"]
    PMModel["PathsManagerModel (Pure C++20 State + paths.json)"]
    SPModel["SamplePickerModel (DirectorySelect Tree Logic)"]
    OSDialog["IFileDialogBackend::openDirectory (Ctrl-o Fallback)"]
    State["ProjectState (Commands, Recording, Export, Library Roots)"]
    Catalog["PluginCatalog (Subprocess Scan + Blacklist)"]

    UI_Triggers --> Router
    Router --> PMOverlay
    Router --> SPOverlay
    PMOverlay --> PMModel
    PMOverlay -->|"a / Enter (pick folder)"| SPOverlay
    SPOverlay --> SPModel
    SPOverlay -->|"Ctrl-o / OS button"| OSDialog
    SPModel -->|"confirmed dir"| State
    OSDialog -->|"confirmed dir"| State
    PMModel <-->|"persist paths.json / migrate browser_roots.json"| State
    State --> Catalog
```

## Decisions

### 1. Extend `SamplePickerModel` / `SamplePickerOverlay` with `SamplePickerTargetKind::DirectorySelect`
- **Choice**: Add `SamplePickerTargetKind::DirectorySelect` and a `DirectoryPickPurpose` enum (`AddSampleRoot`, `AddPluginPath`, `ScanPluginDir`, `OpenBrowserDir`, `SetRecordingsDir`, `SetExportDir`) rather than creating a separate duplicate tree-picker component.
- **Rationale**: Reuses the existing, well-tested Tree navigation, `/` inline fuzzy filter, `Ctrl-v` clipboard path sanitizer, `Ctrl-0..9` root jumps, scroll math, and offscreen overlay rendering.
- **Directory Picker Ergonomics (Least Surprising Vim/Telescope Behavior)**:
  - Opens directly in `Tree` mode (the `FUZZY`/`TREE` pills are hidden or replaced by a `DIRECTORY PICKER` header + purpose badge like `-> Add Plugin Path`, plus a clickable `[Select This Folder]` button).
  - Lists `../` (parent, `isParentDir = true`), `./` (`[SELECT CURRENT DIR]`, `isCurrentDir = true`, badge `USE`, `fullPath = treeDir_`), followed by sorted subdirectories only (no audio file clutter; auto-audition disabled).
  - `j`/`k`/`Up`/`Down`/`Ctrl-j`/`Ctrl-k`/`0`/`$` navigate rows; `l` descends into a highlighted subdirectory; `h`/`-`/`Backspace` ascends to parent.
  - `Enter` on `./` confirms `treeDir_`; `Enter` on `../` ascends; `Enter` on a subdirectory descends into it (so `Enter` matches standard Tree mode and never surprises users expecting `Enter` to open a folder).
  - `Space` or `Ctrl-Enter` on any subdirectory confirms that highlighted subdirectory immediately (or `treeDir_` if on `./` or `../`), enabling 1-keystroke confirmation without descending.
  - `Ctrl-o` (or clicking `Ctrl-o OS Dialog`) invokes `IFileDialogBackend::openDirectory(treeDir_, ...)` and routes the chosen path to the exact same `DirectoryPickPurpose` completion handler.
  - Right preview pane displays **Directory Info** (full path, subdirectory count, audio/plugin file counts, and keybinding legend) instead of an audio waveform.
- **Alternative Considered**: A separate `DirectoryPickerModal` class. Rejected because it would duplicate 400+ lines of tree browsing, filtering, clipboard sanitization, and scrolling logic.

### 2. Pure C++20 `PathsManagerModel` & `paths.json` Schema with Backward-Compatible Migration
- **Choice**: Create `src/model/PathsManagerModel.h/.cpp` owning:
  - `struct PluginPathEntry { std::string path; bool isDefault = false; bool enabled = true; };`
  - `std::vector<PluginPathEntry> pluginPaths_`
  - `std::vector<std::string> sampleRoots_`
  - `std::string recordingsDir_` (empty = default: `<projectDir>/recordings` or `<tmp>/leeos_recordings`)
  - `std::string exportDir_` (empty = default: project dir / browser dir / CWD)
  - UI navigation state for the 3-tab modal (`activeTab_`, `selectedRow_`, `scrollOffset_`, `showingBlacklist_`) so modal key handling is 100% pure C++20 and unit-testable without JUCE GUI.
- **JSON Schema (`~/.config/LeeOsDAW/paths.json`)**:
  ```json
  {
    "version": 1,
    "pluginPaths": [
      { "path": "/usr/lib/clap", "isDefault": true, "enabled": true },
      { "path": "/opt/my-synths", "isDefault": false, "enabled": true }
    ],
    "sampleRoots": [ "/home/user/Samples/Drums" ],
    "recordingsDir": "",
    "exportDir": ""
  }
  ```
- **Default Merging & Deduplication**:
  - On load (or construction with injected default search paths), canonicalized/normalized built-in OS defaults (`PluginCatalog::defaultLinuxSearchPaths()`) are always present with `isDefault = true`. Saved `enabled` flags for defaults override the initial `true`; custom entries (`isDefault = false`) are appended deduplicated.
  - Deleting a path (`removePluginPath`) refuses `isDefault == true` entries and returns an actionable error (`"Default OS paths cannot be removed; press Space to disable"`).
- **Legacy `browser_roots.json` Migration**:
  - If `paths.json` does not exist when `loadFromDisk()` runs and `legacyRootsPath` (`browser_roots.json`) exists, import its `roots` array into `sampleRoots_` and persist `paths.json` (leaving `browser_roots.json` untouched).
  - `ProjectState::setLibraryRootsFilePath(path)` remains supported for existing tests: if pointed at a `browser_roots.json` path, it configures `PathsManagerModel` with that file as its persistence/legacy path so all existing unit/integration tests pass unchanged.
- **Auto-Save on `:scan <dir>`**:
  - When `cmd::ScanPlugins` has a non-empty `directory`, `ProjectState` calls `pathsManager_.addPluginPath(dir)` (deduplicated, `enabled = true`, persisted to `paths.json`) before invoking `pluginScanCallback_(dir)`.
  - When `cmd::ScanPlugins` has an empty `directory`, `ProjectState` iterates `pathsManager_.enabledPluginPaths()` (or passes them to the scan callback) so disabled defaults are skipped and enabled custom paths are included.

### 3. `InputMode::PathsManager` & `PathsManagerOverlay`
- **Choice**: Add `InputMode::PathsManager` (`"PATHS"` in `inputModeName`) to `ProjectCommand.h` and `ModalInputRouter`.
  - When `WorkspaceComponent` opens the Paths Manager (via `:paths`, `:pluginpaths`, `/` Palette, or `BrowserPane` `Paths` button), `router_.openPathsManager()` sets `InputMode::PathsManager` and `pathsManagerOverlay_.setVisible(true)`.
  - While `InputMode::PathsManager` is active, `WorkspaceComponent::handleKeyInput` forwards keys to `PathsManagerModel::handleKey(key)` (returning a `PathsManagerKeyResult` action struct—identical pattern to `SamplePickerModel`), and `Escape` always closes the overlay and returns `ModalInputRouter` to `InputMode::Normal`.
  - When the user presses `a` (or `Enter` on Tab 3) inside Paths Manager to pick a folder, `WorkspaceComponent` opens the Unified Directory Picker (`InputMode::SamplePicker` in `DirectorySelect` mode) with a `returnToPathsManager = true` flag; on confirm or cancel, focus returns smoothly to `PathsManager` with updated data!
- **Blacklist View (`B` on Tab 1)**:
  - Pressing `B` on Tab 1 toggles a compact blacklist sub-view (or inline confirmation banner) showing quarantined plugin paths from `PluginCatalog::blacklist()`, where pressing `c`/`Enter` invokes `PluginCatalog::clearBlacklist()` (persisting empty `plugin_blacklist.json`) and `Esc`/`B` returns to the Plugin Paths list.

### 4. Recording & Export Path Resolution
- **Recordings (`cmd::ToggleRecording`)**:
  - `PathsManagerModel::resolvedRecordingsDir(currentProjectPath)`: if `recordingsDir_` is non-empty, returns `fs::path(recordingsDir_)`; else if `currentProjectPath` is non-empty, returns `currentProjectPath.parent_path() / "recordings"`; else returns `fs::temp_directory_path() / "leeos_recordings"`.
- **Export (`cmd::ExportAudio` & `launchOsExportWavDialog`)**:
  - `PathsManagerModel::resolvedExportDir(currentProjectPath, browserDir)`: if `exportDir_` is non-empty, returns `fs::path(exportDir_)`; else falls back to `currentProjectPath.parent_path()` -> `browserDir` -> empty.
  - In `cmd::ExportAudio`, if `!c.outputPath.empty()` and `pathsManager_.exportDir()` is non-empty and `fs::path(c.outputPath)` has no parent path (bare filename like `mix.wav`), resolve it as `fs::path(exportDir_) / c.outputPath`. Explicit paths with directory separators remain untouched.

## Testability Seams & Verification Plan

### Unit-Test Seams (Pure C++20, Zero GUI / Zero Audio Device)
1. **`PathsManagerModel` unit seam**:
   - Constructor accepts injectable `pathsJsonPath`, `legacyBrowserRootsPath`, and `defaultPluginPaths` vector (so tests use isolated `std::filesystem::temp_directory_path()` directories and deterministic mock default paths—never touching `~/.config/LeeOsDAW`).
   - Full round-trip serialization, legacy `browser_roots.json` migration, deduplication, default-path toggle vs. delete-rejection, tab/row navigation, and `handleKey` action emission tested headlessly.
2. **`SamplePickerModel` `DirectorySelect` unit seam**:
   - Tested against a temporary directory hierarchy: `../` and `./` rows, subdirectories-only filtering, `j`/`k`/`l`/`h`/`-`/`/`/`0`/`$`, `Enter` on `./` vs. subdir, `Space` / `Ctrl-Enter` immediate confirm, `Ctrl-v` path jump, `Ctrl-o` OS fallback flag, `Esc` filter clear vs. close.
3. **`CommandParser` & `ModalInputRouter` unit seam**:
   - Parse tests for `:paths`, `:pluginpaths [list|add [dir]|rm <idx>|toggle <idx>]`, `:scan!`, `:browser!`, `:roots add` (now emitting `OpenDirectoryPicker` instead of raw `OpenFileDialog`).
   - Mode transition tests for `InputMode::PathsManager`, `Esc` -> `NORMAL`, and zero key leak to underlying panes.
4. **`PluginCatalog` blacklist clear seam**:
   - Using `MockPluginScanner`, simulate crash -> verify blacklisted + persisted -> call `clearBlacklist()` -> verify cleared + persisted -> re-scan succeeds.

### Integration & Offscreen UI Smoke Seams (Zero Real X11 Windows)
- **Headless `ProjectState` integration**:
  - `:scan <dir>` auto-saves custom path to `paths.json` and scans via mock callback; `:scan` scans only enabled paths; `:rec` writes take WAV into configured `recordingsDir`; `:export mix.wav` writes WAV into configured `exportDir`.
- **Offscreen `WorkspaceComponent` UI smoke tests**:
  - Inject a `MockFileDialogBackend` (implementing `IFileDialogBackend`) to test `Ctrl-o` fallback deterministically without spawning GTK/portal dialogs.
  - Paint `SamplePickerOverlay` (in `DirectorySelect` mode), `PathsManagerOverlay` (all 3 tabs + Blacklist view), `BrowserPane` (`Paths` header button), and `StatuslineBar` (`PATHS` badge) into offscreen `juce::Image` buffers with zero native windows.
  - Exercise end-to-end flows: `BrowserPane` `Paths` button click -> `PathsManagerOverlay` opens -> `a` -> `DirectorySelect` opens -> confirm dir -> returns to `PathsManager` with new path persisted.

### Sanitizers & Regression Verification
- Run full `ctest` suite across all 4 CMake presets:
  - `default` (RelWithDebInfo)
  - `asan-ubsan` (AddressSanitizer + UndefinedBehaviorSanitizer)
  - `tsan` (ThreadSanitizer — verifying async sample re-index & recording writer thread interactions)
  - `radsan` (Clang Realtime Sanitizer — verifying zero RT-thread allocations/locks during recording into custom `recordingsDir` and sample audition)
- Verify existing golden-render / offline export determinism tests remain green.

## Risks / Trade-offs

- **[Risk] Existing tests expect `:roots add` (no args) to set `FileDialogRequest::Kind::OpenDirectory`** → **Mitigation**: Audit all tests referencing `OpenFileDialog` / `roots add`; route `:roots add` through the Unified Directory Picker (`DirectoryPickerRequest`) while keeping `IFileDialogBackend::openDirectory` reachable via `Ctrl-o` and tested explicitly.
- **[Risk] Default Linux search paths vary across machines/containers in CI** → **Mitigation**: Inject `defaultPluginPaths` into `PathsManagerModel` in unit tests so tests never depend on `/usr/lib/clap` existing on the test runner; in production, `exists`/`missing` badges gracefully display missing system directories without error.
- **[Risk] Return-to-Paths-Manager modal stacking when opening Directory Picker from Paths Manager** → **Mitigation**: Track a single `bool returnToPathsManagerOnClose_` flag in `WorkspaceComponent` (no arbitrary modal stack needed) and explicitly test both confirm and `Esc`-cancel transitions back to `PathsManager`.
