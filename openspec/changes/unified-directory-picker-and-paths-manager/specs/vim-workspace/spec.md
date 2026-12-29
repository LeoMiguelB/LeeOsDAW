# Spec Delta: vim-workspace

## ADDED Requirements

### Requirement: Unified in-app Neovim-style Directory Picker with native OS fallback
The system SHALL provide a unified floating Neovim-style Tree Directory Picker as the default folder-selection UI for every directory-picking action—adding Sample Roots, adding Plugin Scan Directories, picking and scanning a plugin folder, opening a Browser directory, and setting Recordings or Export directories—while offering `Ctrl-o` (and a clickable button) as a non-blocking fallback to the native OS folder dialog.

#### Scenario: Navigating and confirming a folder via keyboard in the Directory Picker
- **WHEN** a folder-selection action opens the Unified Directory Picker
- **THEN** the modal opens in directory-only Tree mode displaying `../` (parent), `./` (select current directory), and sorted subdirectories; `j`/`k`/`0`/`$` navigate rows, `l` or `Enter` on a subdirectory descends into it, `h`/`-`/`Backspace` ascends to the parent directory, `/` activates inline subdirectory filtering, `Ctrl-v` jumps to a pasted directory path, `Ctrl-1..9` jumps to a bookmarked Sample Root, `Enter` on `./` (or `Space` / `Ctrl-Enter` on any row) confirms the target directory and invokes the caller's completion action, and `Escape` clears an active filter first before cancelling back to the caller mode

#### Scenario: Falling back to the native OS folder dialog from the Directory Picker
- **WHEN** the Unified Directory Picker is open and the user presses `Ctrl-o` (or clicks the OS Dialog button) and chooses a directory in the native OS folder dialog
- **THEN** the selected directory is delivered through the exact same completion callback as an in-app confirmation, the picker closes cleanly, and keyboard focus returns to the workspace without leaking keys or blocking audio

#### Scenario: Opening Browser or scanning plugins via bang Ex-commands
- **WHEN** the user executes `:browser!` or `:scan!` in the Command Bar
- **THEN** `:browser!` opens the Unified Directory Picker to choose a folder and opens the docked Browser at that folder on confirmation, and `:scan!` opens the Unified Directory Picker to choose a folder, saves it as an enabled custom plugin path, and scans it on confirmation

### Requirement: Floating three-tab Paths Manager modal
The system SHALL provide a centered floating Paths Manager modal (`InputMode::PathsManager`, statusline badge `PATHS`) reachable via `:paths`, `:pluginpaths`, the `/` Fuzzy Palette entry `"Manage Directories & Plugin Paths (:paths)"`, and a clickable `Paths` button in the docked `BrowserPane` header, with `Tab` / `Shift+Tab` / `1` / `2` / `3` (or mouse tab clicks) switching between three tabs and `Escape` always returning to `NORMAL` mode without leaking keys to underlying panes.

#### Scenario: Managing Plugin Paths in tab 1
- **WHEN** the user opens `:paths` on `[1] Plugin Paths`
- **THEN** the modal lists built-in OS default search paths (marked `[DEFAULT]`) and user custom paths with `[x]`/`[ ]` enabled indicators, `exists`/`missing` badges, and discovered plugin counts; `j`/`k`/`0`/`$` navigate, `Space` toggles enabled state, `a` opens the Unified Directory Picker to add a custom path, `d`/`x` removes a custom path (while refusing to delete `[DEFAULT]` entries and directing the user to disable them instead), `s`/`Enter` scans all enabled paths, `S` scans only the highlighted path, and `B` toggles/clears the quarantined plugin blacklist view

#### Scenario: Managing Sample Roots in tab 2
- **WHEN** the user switches to `[2] Sample Roots`
- **THEN** the modal displays numbered roots `[1..9]` matching `gf` `Ctrl-1..9` with `exists`/`missing` badges and indexed sample counts; `a` opens the Unified Directory Picker to add a root, `d`/`x` removes the highlighted root, `r` triggers asynchronous re-indexing of the sample library, and `Enter` opens the highlighted root in the docked Browser pane and closes the modal

#### Scenario: Managing Recordings and Export directories in tab 3
- **WHEN** the user switches to `[3] Recordings & Export`
- **THEN** the modal displays rows for **Recordings Directory** and **Export Directory** showing each resolved path and `[DEFAULT]` vs. custom status; `a`/`Enter` opens the Unified Directory Picker to set a custom directory, and `d`/`x`/`Backspace` resets the highlighted entry back to its default behavior

### Requirement: Plugin path Ex-commands
The system SHALL parse and execute `:paths`, `:pluginpaths [list|add [dir]|rm <idx>|toggle <idx>]`, `:scan!`, and `:browser!` in the Command Bar with deterministic validation errors on invalid indices or malformed arguments.

#### Scenario: Managing plugin paths via `:pluginpaths` Ex-commands
- **WHEN** the user runs `:pluginpaths add /opt/my-plugins`, `:pluginpaths toggle 1`, `:pluginpaths list`, and `:pluginpaths rm <customIdx>`
- **THEN** each command updates the persistent paths configuration immediately, refuses deletion of built-in default entries with a clear error message, and reports updated status in the statusline
