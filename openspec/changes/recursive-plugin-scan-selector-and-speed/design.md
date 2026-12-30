# Design

## Context

See [proposal.md](proposal.md) for motivation and scope. This design covers three cohesive areas across `src/model/` and `src/ui/` with zero audio-thread impact:
1. Recursive, cycle-safe, bundle-pruning plugin directory scanning in `PluginCatalog::scanDirectory`.
2. Upgrading `FuzzyPaletteModel` + `FuzzyPaletteOverlay` + `WorkspaceComponent` into a scrollable, tabbed keyboard-centric Selector Window with right-aligned shortcut/format pills, plus inline keybind hints in context menus across `MixerPane`, `ChannelRackPane`, `TransportBar`, and `PlaylistPane`.
3. Extending `ModalInputRouter`'s speed multiplier cycle to `1x -> 4x -> 8x -> 12x -> 24x -> 1x` and wiring it uniformly in `NORMAL`, `VISUAL`, and `PLAYLIST GRAB` modes.

All three changes preserve strict real-time audio safety: zero heap allocations, locks, or filesystem operations occur on the audio thread (`AudioEngine::processBlock`).

## Goals / Non-Goals

**Goals:**
- Discover `.clap`, `.vst3`, and `.lv2` plugins at arbitrary nesting depths while never descending into `.vst3`/`.lv2` bundle internals, never looping on symlink cycles, and skipping hidden dot-subdirectories (while allowing hidden scan roots like `~/.vst3`).
- Provide a pure C++20 testable `FuzzyPaletteModel` seam for filter tabs, scrolling, half-page stepping, and shortcut hints, rendered by `FuzzyPaletteOverlay` with zero real X11 windows required in offscreen UI smoke tests.
- Keep `ModalInputRouter` speed scaling deterministic, pure-model testable, and consistent across `NORMAL`, `VISUAL`, and `PLAYLIST GRAB`.
- Keep BOTH `docs/wiki/` and task-based `docs/` + `README.md` synchronized with zero broken links.

**Non-Goals:**
- Asynchronous/background thread plugin scanning UI progress bars (scanning remains synchronous via `SubprocessPluginScanner` / `IPluginScannerProcess`).
- Changing plugin sandbox IPC or audio DSP processing.
- Redesigning `SamplePickerOverlay` or `PathsManagerOverlay` (only `FuzzyPaletteOverlay` and the four context menus are updated).

## Architecture & Data Flow

```mermaid
flowchart TD
    subgraph PluginScan["1. Recursive Plugin Scanner (src/model/PluginCatalog.cpp)"]
        Root["scanDirectory(dir)"] --> CanonRoot["Canonicalize root + insert into visitedDirs"]
        CanonRoot --> RecIter["recursive_directory_iterator(dir, skip_permission_denied)"]
        RecIter --> CheckHidden{"Hidden child dir/file?\n(depth >= 0, name starts with '.')"}
        CheckHidden -- Yes --> PruneHidden["disable_recursion_pending() & skip"]
        CheckHidden -- No --> CheckBundle{"formatFromPath(entry)?"}
        CheckBundle -- ".vst3 / .lv2 / .clap" --> PruneBundle["disable_recursion_pending() if dir\nprobeSingle(path, fmt)"]
        CheckBundle -- None --> CheckDir{"is_directory(entry)?"}
        CheckDir -- Yes --> CycleGuard{"canonical(entry) in visitedDirs?"}
        CycleGuard -- Yes --> PruneCycle["disable_recursion_pending()"]
        CycleGuard -- No --> Descend["Insert canonical path & descend"]
    end

    subgraph Selector["2. Selector Window (Model + UI)"]
        Router["ModalInputRouter\n(FuzzyPalette mode)"] -->|query, Ctrl-j/k/n/p, Ctrl-d/u, Up/Down, Tab| WS["WorkspaceComponent"]
        WS --> Model["FuzzyPaletteModel\n(entries, activeTab, scrollOffset, shortcutHint)"]
        Model --> Overlay["FuzzyPaletteOverlay\n(Header, Tabs, Scrollable Rows + Pills, Footer)"]
    end

    subgraph Speed["3. Extended Speed Multiplier"]
        KeyF["Key 'f' in NORMAL / VISUAL / PLAYLIST GRAB"] --> Cycle["cycleSpeedMultiplier()\n1 -> 4 -> 8 -> 12 -> 24 -> 1"]
        Cycle --> Eff["effectiveSpeedMultiplier(key)\nalt ? max(4, speed) : speed"]
        Eff --> Motions["NORMAL / VISUAL / GRAB motions"]
        Cycle --> Status["StatuslineBar\n(SPD 4x / 8x / 12x / 24x)"]
    end
```

## Decisions

### Decision 1: Recursive Traversal with Bundle Pruning & Canonical Cycle Guard in `PluginCatalog::scanDirectory`
- **Choice**: Use `std::filesystem::recursive_directory_iterator` with `std::filesystem::directory_options::skip_permission_denied | std::filesystem::directory_options::follow_directory_symlink` (or manual symlink resolution check) combined with a `std::unordered_set<std::string> visitedDirs` initialized with `std::filesystem::canonical(dir, ec)`.
- **Details**:
  - Checking `formatFromPath(entry.path())` BEFORE descending ensures `.vst3` and `.lv2` bundle directories call `it.disable_recursion_pending()` and are probed exactly once as a plugin bundle, never descending into `Contents/x86_64-linux/`.
  - Hidden-entry check runs only on iterated children (`entry.path().filename().string()` starting with `'.'`), never on the passed root `dir`, so hidden root directories like `~/.vst3`, `~/.clap`, and `~/.lv2` are always traversed while nested `.git`/`.cache` folders are pruned with `it.disable_recursion_pending()`.
  - When an iterated entry is a directory (including a symlink to a directory), resolve `std::filesystem::canonical(entry.path(), ec)`. If `ec` is set or `!visitedDirs.insert(canon.string()).second`, call `it.disable_recursion_pending()` and skip to guarantee termination on symlink cycles.
  - Increment the iterator with `it.increment(ec)` and break/recover safely if an `error_code` occurs mid-traversal.
- **Alternative Considered**: Manual DFS stack like `SampleLibraryIndex::scanRootsSync`. Using `recursive_directory_iterator` with `skip_permission_denied` + `disable_recursion_pending()` is concise, standard, and directly satisfies the bundle-pruning contract while preserving identical cycle-safety via `visitedDirs`.

### Decision 2: Pure-Model Selector State in `FuzzyPaletteModel`
- **Choice**: Keep all selector state (entries with `shortcutHint`, active `SelectorTab` (`All`, `Effects`, `Instruments`, `Actions`), `selectedIndex_`, `scrollOffset_`, `visibleRows_`, `contextTitle_`, and `emptyHint_`) inside pure C++20 `FuzzyPaletteModel` (`src/model/FuzzyPalette.h/.cpp`).
- **Details**:
  - Add `std::string shortcutHint;` to `FuzzyEntry`.
  - Add `enum class SelectorTab : uint8_t { All, Effects, Instruments, Actions };` plus `setTabFilterEnabled(bool)`, `cycleTab(int delta = 1)`, `activeTab()`, `setVisibleRows(int)`, `scrollOffset()`, `moveSelection(int delta)`, `pageSelection(int direction)` (moves by `std::max(1, visibleRows_ / 2)`), and `scrollBy(int delta)`.
  - `ensureSelectionVisible()` clamps `scrollOffset_` whenever `selectedIndex_` or `matches_` changes so `selectedIndex_` is always within `[scrollOffset_, scrollOffset_ + visibleRows_ - 1]`.
  - `recomputeMatches()` filters entries by `activeTab_` (when tab filtering is enabled: `Effects` -> `Plugin && !isInstrument`, `Instruments` -> `Plugin && isInstrument`, `Actions` -> `Action || Parameter`), then fuzzy-scores against `label`, `detail`, and `shortcutHint`.
  - Note on `Ctrl-u` vs query clear in `FuzzyPalette` mode: In `WorkspaceComponent::handleKeyInput` (which intercepts Selector navigation keys before `router_.handleKey`), `Ctrl-d` and `Ctrl-u` perform half-page scroll down/up in the selector list; `Ctrl-j`/`Ctrl-n`/`Down` move down 1 row; `Ctrl-k`/`Ctrl-p`/`Up` move up 1 row; `Tab` cycles filter tabs (when opened in general `All` mode). `Ctrl-w` and `Backspace` continue editing the query in `ModalInputRouter::handleFuzzyPalette`.
- **Alternative Considered**: Managing scroll offset and tab filtering inside `FuzzyPaletteOverlay` (JUCE component). Keeping it in `FuzzyPaletteModel` gives 100% headless unit-test coverage with zero GUI dependencies.

### Decision 3: Selector Window Layout & Context Menus (`FuzzyPaletteOverlay` & Panes)
- **Choice**: Render `FuzzyPaletteOverlay` in four clean vertical regions:
  1. **Context Title Header** (`24px`): e.g., `Select FX Plugin -> Insert 1`, `Select Instrument -> Ch 1`, or `Command & Plugin Selector`, plus inline filter tab pills `[All] [Effects] [Instruments] [Actions]` when in general mode.
  2. **Query Input Bar** (`28px`): `/ <query>` with match counter (`N/M`) right-aligned.
  3. **Scrollable Match List**: Renders rows `[scrollOffset_, scrollOffset_ + visibleRows_)` with kind badge (`[ACTION]`, `[PLUGIN]`, `[PARAM]`), primary label, optional muted detail, and right-aligned pill for `shortcutHint` (e.g. `[Space]`, `[ga]`, `[CLAP]`). When `matches_` is empty and `emptyHint_` is set (in `EffectsOnly` / `InstrumentsOnly` with zero plugins), displays `"No plugins found — run :paths or :scan! to add plugin folders"`. Supports `mouseWheelMove` calling `model_.scrollBy(...)` and `rowAtY(y)` offset by `scrollOffset_`.
  4. **Footer Keybind Legend** (`22px`): `Ctrl-j/k: Move  Ctrl-d/u: Page  Tab: Filter  Enter: Select  Esc: Close` (omitting `Tab: Filter` when pre-filtered to `EffectsOnly` / `InstrumentsOnly`).
- **Context Menu Inline Hints**: Update `juce::PopupMenu::addItem` labels in `MixerPane.cpp`, `ChannelRackPane.cpp`, `TransportBar.cpp`, and `PlaylistPane.cpp` to append concise parenthesized shortcut/Ex-command hints (e.g. `"Add FX Plugin...  (a)"`, `"Open GUI  (go)"`, `"Fit to Bars...  (:fit)"`), preserving existing menu item IDs and callbacks so no mouse behavior regresses.

### Decision 4: Extended Speed Multiplier (`1x -> 4x -> 8x -> 12x -> 24x -> 1x`) + `VISUAL` Parity
- **Choice**: Extract a single private helper `void ModalInputRouter::cycleSpeedMultiplier() noexcept` implementing `1 -> 4 -> 8 -> 12 -> 24 -> 1` and setting `lastStatusMessage_ = "Speed: " + std::to_string(speedMultiplier_) + "x";`.
- **Wiring**:
  - Call `cycleSpeedMultiplier()` on unmodified `f` in `handleNormal`, `handleVisual`, and `handlePlaylistGrab`.
  - In `handleVisual`, apply `const int spd = effectiveSpeedMultiplier(key);` to `h`/`l` (Channel Rack steps, Piano Roll ticks, Playlist ticks) and `j`/`k` (Mixer fader nudges, Playlist/ChannelRack/PianoRoll vertical motions matching `handleNormal`), preserving `Alt+h/j/k/l` (`std::max(4, speedMultiplier_)`).
  - In `StatuslineBar::paint`, ensure the `SPD 12x` / `SPD 24x` badge width (e.g. `66px` instead of `58px`) comfortably fits two-digit multipliers without clipping.

## Unit-Test Seams & Verification Strategy

- **Pure C++20 Unit-Test Seams (no audio device, no GUI window)**:
  - `PluginCatalog` + `MockPluginScanner` (`tests/test_plugin_hosting.cpp`): Create temp directory trees with nested vendor folders (`EssentialSounds/CLAP/Synth.clap`, `EssentialSounds/VST3/Comp.vst3/Contents/x86_64-linux/Comp.so`, `EssentialSounds/LV2/Eq.lv2/manifest.ttl`), hidden root (`.vst3`), hidden child (`.hidden/Ignored.clap`), and a directory symlink cycle (`loop -> root`). Verify exact probe paths, probe counts (`probeCallCount()`), and zero infinite loops.
  - `FuzzyPaletteModel` (`tests/test_fuzzy_palette.cpp` or `tests/test_modal_input.cpp`): Verify `shortcutHint` storage/matching, `Tab` cycling across `All`/`Effects`/`Instruments`/`Actions`, `scrollOffset_` auto-following `selectedIndex_` on `moveSelection`/`pageSelection`/`scrollBy`, and empty-plugin hint state.
  - `ModalInputRouter` (`tests/test_modal_input.cpp`): Verify `f` cycles `1 -> 4 -> 8 -> 12 -> 24 -> 1` in `NORMAL`, `VISUAL`, and `PLAYLIST GRAB`; verify `VISUAL` mode `h`/`l`/`j`/`k` scales by `speedMultiplier_` and `Alt+h/j/k/l` uses `std::max(4, speedMultiplier_)`.
- **Offscreen JUCE UI Smoke Tests (zero real X11 windows)**:
  - `tests/test_ui_smoke.cpp`: Render `FuzzyPaletteOverlay` and `StatuslineBar` into offscreen `juce::Image` (`juce::Graphics`) across populated, scrolled, tabbed, empty-plugin-hint, and `SPD 24x` states; verify `WorkspaceComponent` keyboard routing (`Ctrl-j`/`Ctrl-k`/`Ctrl-d`/`Ctrl-u`/`Tab`/`Enter`/`Esc`), `simulateFuzzyRowClick` with non-zero `scrollOffset_`, and context menu helper/smoke coverage.
- **4-Preset Sanitizer & Full-Suite Verification Matrix**:
  - `dev-debug`: full unit + integration + offscreen UI smoke tests (`ctest --preset dev-debug`).
  - `dev-asan-ubsan`: memory safety & undefined behavior verification across recursive symlink traversal, selector scrolling, and modal routing.
  - `dev-tsan`: concurrency/thread-safety verification across full headless engine & UI smoke suites.
  - `dev-release`: optimized build + full test suite verification.

## Risks / Trade-offs

- **Risk**: `Ctrl-u` in `FuzzyPalette` mode previously cleared `fuzzyQuery_` inside `ModalInputRouter::handleFuzzyPalette`. Reassigning `Ctrl-u` to half-page scroll up in `WorkspaceComponent` changes what `Ctrl-u` does when the Selector Window is open.
  - **Mitigation**: Keep `Backspace` and `Ctrl-w` for query editing (plus `Esc` to close/clear), document `Ctrl-d/u: Page` clearly in the Selector Window footer legend and both wiki/workflow docs, and update any existing test that assumed `Ctrl-u` cleared the fuzzy query.
- **Risk**: Broken or circular symlinks inside user plugin folders could cause `std::filesystem::canonical` to throw if the non-`error_code` overload were used.
  - **Mitigation**: Strictly use `std::error_code` overloads for every `std::filesystem` call (`exists`, `is_directory`, `canonical`, `recursive_directory_iterator`, `increment`) so malformed/dangling symlinks are skipped gracefully without exceptions.
- **Risk**: Two-digit speed badges (`SPD 12x`, `SPD 24x`) could truncate in the `58px` `StatuslineBar` badge rect.
  - **Mitigation**: Widen the `StatuslineBar` speed badge rect to `66px` and verify visually via offscreen `StatuslineBar` paint smoke test.
