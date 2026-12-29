# Spec Delta

## ADDED Requirements

### Requirement: OS clipboard paste and prompt line editing
The system SHALL support pasting text from the OS clipboard (`Ctrl+V`, `Ctrl+Shift+V`, `Shift+Insert`) into modal text prompts (`CommandBar`, `FuzzyPalette`, and `SamplePicker`), ignoring control-modified printable keys from literal insertion, and supporting `Ctrl+U` (clear prompt) and `Ctrl+W` (delete previous word).

#### Scenario: Pasting a spaced path or file URI into the command bar
- **WHEN** the user copies `file:///home/user/My%20Drums/Kick%2001.wav` or a multi-line string containing `/home/user/My Drums/Kick 01.wav` and presses `Ctrl+V` in `CommandBar` after `:load 1 `
- **THEN** the system decodes the `file://` URI, strips newlines, takes the first non-empty line, wraps the spaced path in quotes, inserts `"/home/user/My Drums/Kick 01.wav"`, and never inserts a literal `v`

#### Scenario: Clearing or deleting a word in a prompt
- **WHEN** the user presses `Ctrl+W` or `Ctrl+U` inside `CommandBar`, `FuzzyPalette`, or `SamplePicker`
- **THEN** `Ctrl+W` removes the trailing word (plus adjacent whitespace) and `Ctrl+U` clears the active prompt text

#### Scenario: Control-modified letters never leak as literal text
- **WHEN** the user presses an unhandled `Ctrl+<letter>` chord in `CommandBar`, `FuzzyPalette`, or `SamplePicker`
- **THEN** no literal ASCII character is appended to the prompt text

### Requirement: Floating Neovim-style Sample Picker modal
The system SHALL provide a centered floating Sample Picker modal opened via `gf` in Normal mode, `:pick` / `:samples`, or `:load` with no path argument (or channel only), showing the target channel badge and capturing keyboard input without leaking keys to underlying panes.

#### Scenario: Opening the picker targeted at the focused channel
- **WHEN** the user focuses Channel 2 and presses `gf` (or runs `:pick` or `:load`)
- **THEN** the floating Sample Picker opens targeting Channel 2, shows `PICKER` in the bottom statusline, and `Escape` closes the picker (clearing any non-empty filter text first in `TREE` filter mode)

#### Scenario: Switching between Fuzzy and Tree modes
- **WHEN** the user presses `Tab` while the Sample Picker is open
- **THEN** the modal toggles between `FUZZY` mode (recursive multi-token search across indexed roots) and `TREE` mode (directory hierarchy navigation with `j`/`k`, `l`/`Enter` descend or load, `h`/`-` parent `..`, `0`/`$` jump start/end, and `/` inline filter)

#### Scenario: Multi-token fuzzy matching and navigation
- **WHEN** the user types `snare tight` in `FUZZY` mode and moves selection with `Ctrl+j`, `Ctrl+k`, `Ctrl+n`, `Ctrl+p`, or arrow keys
- **THEN** the space character is appended to the fuzzy query (not swallowed as audition), results match items containing all tokens with highlighted match positions, and the selection moves cleanly with clamping/wrapping

#### Scenario: Triggering audition inside Fuzzy and Tree modes
- **WHEN** the user presses `Ctrl+Space` anywhere in the Sample Picker (or plain `Space` in `TREE` mode when inline filter is inactive), or toggles `Ctrl+a` auto-audition
- **THEN** the currently highlighted audio file is auditioned immediately without overwriting the target channel, and toggling `Ctrl+a` switches automatic preview playback when the selection changes

#### Scenario: Loading samples with close, stay-open, and new-channel actions
- **WHEN** an audio file is highlighted in the Sample Picker and the user presses `Enter`, `Ctrl+Enter`, or `Shift+Enter`
- **THEN** `Enter` loads the sample into the target channel and closes the modal, `Ctrl+Enter` loads it and leaves the modal open for rapid swapping, and `Shift+Enter` creates a new channel named from the file stem and loads the sample into it

#### Scenario: Pasting a direct file or directory path in the picker
- **WHEN** the user presses `Ctrl+V` inside the Sample Picker with a valid directory path or audio file path on the clipboard
- **THEN** a directory path switches `TREE` mode into that directory, and a valid audio file path navigates to its parent folder and highlights the file

### Requirement: Persistent sample library roots and scope switching
The system SHALL persist bookmarked sample library root directories across sessions (shared by the Sample Picker and Browser pane), expose `[0] All` plus `[1..9]` root scopes via `Ctrl+0..9` inside the picker, and allow managing roots via `Ctrl+b` and `:roots [add <dir>|rm <index>|list]`.

#### Scenario: Adding and scoping to a library root
- **WHEN** the user runs `:roots add /path/to/Drums` (or confirms a folder with `Ctrl+b`) and presses `Ctrl+1` in the Sample Picker
- **THEN** the root persists to disk, appears in both the Sample Picker root bar and Browser pane, and `Ctrl+1` restricts fuzzy results to that root while `Ctrl+0` searches all roots

#### Scenario: Removing a root cleanly
- **WHEN** the user runs `:roots rm 1`
- **THEN** the root at index 1 is removed from the persisted roots list and future fuzzy searches exclude files solely under that root

### Requirement: Native OS file and folder dialog fallback
The system SHALL provide non-blocking native OS file and folder pickers accessible via `Ctrl+o` inside the Sample Picker, `:load!` / `:load <ch>!`, `:pick os`, and `Ctrl+b` (when adding a root folder), returning focus cleanly to the DAW upon selection or cancel.

#### Scenario: Picking a sample via the OS file dialog
- **WHEN** the user triggers `Ctrl+o` in the Sample Picker or runs `:load!` (or `:pick os`) and chooses a valid audio file
- **THEN** the selected sample loads into the target channel asynchronously, and canceling the dialog leaves channel state unchanged and restores keyboard focus to the workspace

#### Scenario: Adding a library root via the OS folder dialog
- **WHEN** the user presses `Ctrl+b` in the Sample Picker and picks a directory in the OS folder dialog
- **THEN** the directory is saved to the persistent roots list and queued for background sample indexing without blocking UI or audio
