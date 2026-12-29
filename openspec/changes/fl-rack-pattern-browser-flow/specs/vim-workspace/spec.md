# vim-workspace Delta Specification

## ADDED Requirements

### Requirement: Docked Browser audition-first navigation, scrolling, and folder traversal
The system SHALL support auditioning audio files in the docked Browser pane on single-click or `Space`, loading audio files or plugins on double-click or `Enter`, navigating subdirectories and saved library roots, and scrolling vertically via cursor motion or mouse wheel.

#### Scenario: Auditioning an audio file without overwriting the active channel
- **WHEN** the user single-clicks an audio file in the docked Browser pane or presses `Space` while the Browser pane is focused on an audio file
- **THEN** the audio file auditions through the real-time audition engine and the active Channel Rack channel's loaded sample remains unchanged

#### Scenario: Loading an audio file on double-click or Enter
- **WHEN** the user double-clicks an audio file in the docked Browser pane or presses `Enter` while focused on it
- **THEN** the audio file loads into the active Channel Rack channel

#### Scenario: Navigating directories, saved library roots, and scrolling in the Browser
- **WHEN** the user activates a subdirectory or library root via double-click, `Enter`, or `l`, ascends via `../`, `h`, `-`, or `Backspace`, or scrolls with the mouse wheel or `j`/`k`
- **THEN** the Browser updates its directory listing and vertical scroll offset cleanly while keeping the selected row visible

### Requirement: Sample Picker wheel scrolling, zero-root Tree default, and Tree audition key
The system SHALL support mouse-wheel scrolling in the Sample Picker overlay, default to Tree mode when opened with zero configured library roots and an empty index, and audition audio files on `l` in Tree mode instead of immediately loading and closing.

#### Scenario: Opening the Sample Picker with no configured library roots
- **WHEN** the user opens the Sample Picker (`gf`) while no library roots are configured and the sample index is empty
- **THEN** the picker opens directly in Tree mode browsing the filesystem instead of an empty Fuzzy search list

#### Scenario: Pressing l on a directory versus an audio file in Tree mode
- **WHEN** the Sample Picker is in Tree mode with inline filtering inactive and the user presses `l`
- **THEN** pressing `l` on a directory descends into that directory, whereas pressing `l` on an audio file auditions the file without loading it or closing the picker

#### Scenario: Scrolling the Sample Picker list with the mouse wheel
- **WHEN** the user scrolls the mouse wheel over the Sample Picker results list
- **THEN** the visible list scroll offset advances or retreats within bounds without closing the modal

### Requirement: Workspace-wide bracket prefix operator consistency
The system SHALL accept `[` and `]` as a Normal-mode prefix operator across all docked panes, supporting `]p` / `[p` for live pattern cycling globally, `]c` / `[c` for channel cycling in the Piano Roll, and `]]` / `[[` for pan nudging on the current target.

#### Scenario: Cycling patterns and nudging pan with bracket prefixes in any pane
- **WHEN** the user presses `]p` or `[p` in Normal mode from any docked pane, or presses `]]` or `[[`
- **THEN** `]p`/`[p` cycles live patterns globally and `]]`/`[[` nudges pan on the current target with the pending bracket prefix shown in the statusline
