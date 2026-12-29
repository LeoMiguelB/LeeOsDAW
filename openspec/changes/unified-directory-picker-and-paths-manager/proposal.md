# Proposal: Unified Directory Picker & Paths Manager

## Why

LeeOsDAW currently scatters directory selection and path configuration across disconnected mechanisms: `:roots add` opens a blocking OS folder dialog, `:scan` hardcodes `PluginCatalog::defaultLinuxSearchPaths()` with no way to persist custom plugin folders or disable unused defaults, `:browser` requires typing raw paths, and recording/export directories cannot be configured or persisted. Users need a keyboard-first, Vim-native folder picker (with `Ctrl-o` OS fallback) wired consistently to every folder-selection workflow, backed by a single persistent `paths.json` configuration and a floating Paths Manager modal (`:paths`).

## What Changes

- **Unified In-App Directory Picker (Tree-First + `Ctrl-o` OS Fallback)**:
  - Extend `SamplePickerModel` and `SamplePickerOverlay` with a `DirectorySelect` target mode that opens in Neovim-style `Tree` navigation (`j`/`k`/`0`/`$`, `l`/`Enter` descend, `h`/`-`/`Backspace` ascend, `/` inline filter, `Ctrl-v` paste path, `Ctrl-0..9` root jumps, mouse wheel scroll, `Space`/`Ctrl-Enter` or `Enter` on `./` to confirm, and `Ctrl-o` for native `IFileDialogBackend::openDirectory` fallback).
  - Route every folder-selection site in LeeOsDAW through this Unified Directory Picker: adding Sample Roots (`:roots add`, Paths Manager `a`, Sample Picker `Ctrl-b` in Fuzzy mode), adding Plugin Scan Paths (`:pluginpaths add`, Paths Manager `a`), picking and scanning a plugin directory (`:scan!`), opening a folder in the docked Browser (`:browser!`), and selecting custom Recordings or Export directories.
- **Persistent Paths Configuration (`paths.json` + Legacy Migration)**:
  - Introduce a pure C++20 `PathsManagerModel` (`src/model/PathsManagerModel.h/.cpp`) persisted to `~/.config/LeeOsDAW/paths.json` with automatic, non-destructive migration from legacy `browser_roots.json` and injectable file paths for headless tests.
  - Manage three persistent sections: **Plugin Paths** (OS defaults marked `isDefault = true` and toggleable `enabled`, merged with custom paths), **Sample Roots** (ordered list backing `gf` `Ctrl-1..9` and `BrowserPane`), and **Recordings & Export Directories** (`recordingsDir` and `exportDir`).
  - Auto-save explicit directories passed to `:scan <dir>` into custom Plugin Paths (deduplicated, enabled, persisted) and scan all currently enabled default + custom paths when `:scan` is invoked with no arguments.
  - Add `PluginCatalog::clearBlacklist()` so quarantined plugins can be reset cleanly from the Paths Manager.
- **Floating Paths Manager Modal (`:paths`, `:pluginpaths`, `/` Palette, Browser Button)**:
  - Add `InputMode::PathsManager` and a centered floating `PathsManagerOverlay` wired into `ModalInputRouter` and `WorkspaceComponent` (`Esc` always returns to `NORMAL`).
  - Provide three tabs (`Tab` / `Shift+Tab` / `1` / `2` / `3` or mouse click): **`[1] Plugin Paths`** (`Space` toggle, `a` add, `d`/`x` remove custom, `s`/`Enter` scan all enabled, `S` scan highlighted, `B` view/clear blacklist), **`[2] Sample Roots`** (`a` add, `d`/`x` remove, `r` re-index, `Enter` open in Browser), and **`[3] Recordings & Export`** (`a`/`Enter` change via Unified Directory Picker, `d`/`x`/`Backspace` reset to default).
  - Add Ex-commands `:paths`, `:pluginpaths [list|add [dir]|rm <idx>|toggle <idx>]`, `:scan!`, `:browser!`, a `/` Fuzzy Palette entry (`Manage Directories & Plugin Paths (:paths)`), and a clickable `Paths` button in the `BrowserPane` header.

## Capabilities

### New Capabilities
<!-- None; all requirements extend existing cohesive DAW capabilities. -->

### Modified Capabilities
- `vim-workspace`: Add Unified Directory Picker (`DirectorySelect` mode on the floating picker with `Ctrl-o` OS fallback) across all folder-selection sites, the floating 3-tab Paths Manager modal (`InputMode::PathsManager`), Browser header `Paths` button, `/` Palette entry, and Ex-commands `:paths`, `:pluginpaths`, `:scan!`, `:browser!`.
- `plugin-hosting`: Add persistent configurable plugin search paths (`paths.json`, toggleable OS defaults + custom paths), auto-saving custom scan directories on `:scan <dir>`, scanning all enabled paths on `:scan`, and viewing/clearing quarantined blacklisted plugins.
- `live-recording-and-export`: Add persistent configurable default Recordings directory (used by `:rec` / `REC` button when no explicit path is given) and Export directory (used as initial directory for `:export` / Save WAV dialog and bare relative export filenames).

## Impact

- **Model (`src/model/`)**: New `PathsManagerModel.h/.cpp`; updates to `SamplePickerModel.h/.cpp`, `PluginCatalog.h/.cpp`, `ProjectCommand.h`, `CommandParser.cpp`, `ModalInputRouter.h/.cpp`, and `ProjectState.h/.cpp`.
- **UI (`src/ui/`)**: New `PathsManagerOverlay.h/.cpp`; updates to `SamplePickerOverlay.h/.cpp`, `BrowserPane.h/.cpp`, `WorkspaceComponent.h/.cpp`, `StatuslineBar.cpp` (for `PATHS` mode badge), and `src/main.cpp`.
- **Build & Tests**: Add new sources and unit/integration/UI smoke tests to `CMakeLists.txt` and `tests/`. Zero audio-thread allocations or locks; all disk I/O and scanning stay off the RT thread.
- **Docs**: Update BOTH `docs/wiki/` and task-based `docs/` (`docs/index.md`, `docs/keywords.md`, `docs/workflows/`), plus `README.md`.
