# Proposal

## Why

Three daily-driver friction points currently slow down plugin setup, discovery, and timeline navigation in LeeOsDAW:
1. `PluginCatalog::scanDirectory()` uses a flat `std::filesystem::directory_iterator`, so any third-party plugin library organized in nested subdirectories (e.g. `EssentialSounds/CLAP/...`, `EssentialSounds/VST3/...`, `EssentialSounds/Synths/...`) is silently skipped during `:scan`.
2. The floating Fuzzy Palette (`/` / `a`) lacks a context title header, scrollable list navigation (`Ctrl-j`/`Ctrl-k`/`Ctrl-d`/`Ctrl-u`/wheel), filter tabs (`Tab`), right-aligned shortcut/format pills, footer keybind legend, and an actionable empty-plugin hint — and right-click context menus across the Mixer, Channel Rack, Transport Bar, and Playlist omit inline keybind hints that help users learn Vim/Ex shortcuts organically.
3. The persistent movement speed multiplier (`f`) caps at `8x` and is not wired in `VISUAL` mode, making rapid traversal across long arrangements or wide Piano Roll / Mixer ranges slower than necessary.

## What Changes

1. **Recursive Plugin Directory Scanning (`PluginCatalog::scanDirectory`)**:
   - Replace flat `std::filesystem::directory_iterator` in `PluginCatalog::scanDirectory()` (`src/model/PluginCatalog.cpp`) with recursive traversal (`std::filesystem::recursive_directory_iterator` with `std::filesystem::directory_options::skip_permission_denied`) so plugins nested in vendor/category subdirectories are discovered automatically.
   - **Bundle pruning**: When `formatFromPath(entry.path())` identifies a plugin bundle directory (`.vst3`, `.lv2`), invoke `it.disable_recursion_pending()` so the bundle is probed once at its root without descending into internal `Contents/` binaries.
   - **Traversal safety**: Guard against symlink directory cycles via a canonical-path visited set (matching `SampleLibraryIndex::scanRootsSync`) and skip hidden dot-subdirectories while still permitting hidden scan roots such as `~/.vst3`, `~/.clap`, and `~/.lv2`.
2. **Keyboard-Centric Selector Window & Inline Keybind Hints**:
   - Upgrade `FuzzyPaletteModel` (`src/model/FuzzyPalette.h/.cpp`) and `FuzzyPaletteOverlay` (`src/ui/FuzzyPaletteOverlay.h/.cpp`) into a full keyboard-centric **Selector Window**:
     - Add `std::string shortcutHint` to `FuzzyEntry` so every row renders its right-aligned shortcut/format pill (`[Space]`, `[ga]`, `[gp]`, `[gf]`, `[:paths]`, `[F]`, `[u]`, `[CLAP]`, `[VST3]`, `[LV2]`).
     - Add a **context title header** (e.g. `Select FX Plugin -> Insert 1`, `Select Instrument -> Ch 1`, or `Command & Plugin Selector`).
     - Add a **scrollable viewport** (`scrollOffset_` auto-following `selectedIndex_`, mouse wheel scrolling, `Ctrl-d`/`Ctrl-u` half-page paging, `Ctrl-j`/`Ctrl-k`/`Ctrl-n`/`Ctrl-p`/`Up`/`Down` navigation, and `Tab` cycling filter tabs `[All] [Effects] [Instruments] [Actions]` when opened as the general selector).
     - Add a **footer keybind legend** (`Ctrl-j/k: Move  Ctrl-d/u: Page  Tab: Filter  Enter: Select  Esc: Close`).
     - Show an actionable empty-state hint when no plugins exist in `EffectsOnly` or `InstrumentsOnly` mode: `"No plugins found — run :paths or :scan! to add plugin folders"`.
   - Add **inline keybind hints** directly next to menu items across all 4 primary UI context menus (`MixerPane` FX slot menu, `ChannelRackPane` channel label menu, `TransportBar` pattern menu, and `PlaylistPane` audio clip menu).
3. **Extended Speed Multiplier (`1x` -> `4x` -> `8x` -> `12x` -> `24x`) + `VISUAL` Mode Support**:
   - Extend the `f` speed cycle in `ModalInputRouter` from `1 -> 4 -> 8 -> 1` to **`1 -> 4 -> 8 -> 12 -> 24 -> 1`** and wire `f` consistently across `NORMAL`, `VISUAL`, and `PLAYLIST GRAB` modes (scaling `VISUAL` directional motions identically to `NORMAL`).
   - Preserve momentary `Alt+h/j/k/l` (`std::max(4, speedMultiplier_)`).
   - Display `SPD 4x` / `SPD 8x` / `SPD 12x` / `SPD 24x` cleanly in `StatuslineBar`.
4. **Documentation Parity**:
   - Update BOTH deep-reference wiki pages (`docs/wiki/Modes-and-Keybindings.md`, `docs/wiki/Plugins-and-Workflow.md`, `docs/wiki/Mixer-and-Signal-Flow.md`) AND task-based docs (`docs/index.md`, `docs/keywords.md`, `docs/workflows/navigate-and-customize.md`, `docs/workflows/use-plugins.md`) plus `README.md` with zero broken links and Mermaid-only diagrams.

## Capabilities

### New Capabilities
<!-- None — all changes extend existing capabilities. -->

### Modified Capabilities
- `plugin-hosting`: Upgrade plugin directory scanning to safe recursive traversal with `.vst3`/`.lv2` bundle pruning, canonical symlink-cycle protection, and hidden-subdirectory filtering while permitting hidden scan roots.
- `vim-workspace`: Upgrade the Fuzzy Palette into a scrollable, tabbed keyboard-centric Selector Window with shortcut pills, context header, footer legend, and empty-plugin guidance; add inline keybind hints to UI context menus; and extend the persistent speed multiplier to `1x`/`4x`/`8x`/`12x`/`24x` across Normal, Visual, and PlaylistGrab modes.

## Impact

- **Model (`src/model/`)**: `PluginCatalog.cpp` (recursive traversal with bundle pruning & symlink cycle guard), `FuzzyPalette.h/.cpp` (`shortcutHint`, filter tab state, scroll offset, half-page movement), `ModalInputRouter.h/.cpp` (`cycleSpeedMultiplier()` helper for `1->4->8->12->24->1`, `f` in `handleNormal`/`handleVisual`/`handlePlaylistGrab`, `VISUAL` speed-scaled motions, `Ctrl-d`/`Ctrl-u`/`Ctrl-j`/`Ctrl-k`/`Tab` selector navigation).
- **UI (`src/ui/`)**: `FuzzyPaletteOverlay.h/.cpp` (context title header, filter tab bar, scrollable rows with right-aligned shortcut/format pills, footer keybind legend, empty-plugin hint, `mouseWheelMove`), `WorkspaceComponent.h/.cpp` (selector title/tab wiring, keyboard routing for `Ctrl-j`/`Ctrl-k`/`Ctrl-d`/`Ctrl-u`/`Up`/`Down`/`Tab`, populating `shortcutHint` on all entries), `StatuslineBar.cpp` (ensure `SPD 12x`/`SPD 24x` badge fits cleanly), `MixerPane.cpp`, `ChannelRackPane.cpp`, `TransportBar.cpp`, `PlaylistPane.cpp` (inline keybind hints in context menus).
- **Tests (`tests/`)**: Unit tests in `tests/test_plugin_hosting.cpp`, `tests/test_modal_input.cpp`, `tests/test_fuzzy_palette.cpp` (or equivalent suite), and offscreen UI smoke tests in `tests/test_ui_smoke.cpp` (zero real X11 windows), verified across all 4 CMake presets (`dev-debug`, `dev-asan-ubsan`, `dev-tsan`, `dev-release`).
- **Documentation (`docs/`, `docs/wiki/`, `README.md`)**: Synchronized updates to both wiki and task-based docs.
