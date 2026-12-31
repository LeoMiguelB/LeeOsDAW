# vim-workspace Delta Specification

## ADDED Requirements

### Requirement: In-DAW help overlay
The system SHALL present help as a centred modal overlay inside the DAW
window (dimmed scrim, no native title bar, no separate OS window in any path
including startup), with keyboard focus remaining in the workspace, and SHALL
source its content from `src/ui/help_pages/*.md` embedded at build time as the
single source of truth.

#### Scenario: Opening help from F1, ?, and :help
- **WHEN** the user presses `F1`, presses `?` in NORMAL mode, or runs `:help`
- **THEN** the help overlay opens centred over the workspace showing the first
  help page and a page indicator, and no separate OS window is created

#### Scenario: No help window at startup
- **WHEN** the workspace is constructed
- **THEN** no help window or overlay is shown and focus is not stolen

### Requirement: Vim motions inside help
The system SHALL scroll and page help with Neovim motions: `j`/`k`/arrows by
line with counts (`5j`), `Ctrl-d`/`Ctrl-u` half-page, `gg`/`G` top/bottom,
`h`/`l` and `[/` / `]/` previous/next page, all clamped at bounds, and SHALL
swallow all other keys so nothing leaks to underlying panes.

#### Scenario: Counted and half-page scrolling reaches every line
- **WHEN** the user presses `5j`, `Ctrl-d`, and finally `G` in help
- **THEN** the scroll offset advances by 5, by half a page, and to the last
  line of the page with no 8-line cap, clamping at the bottom

#### Scenario: Page navigation updates indicator
- **WHEN** the user presses `l` (or `]/`) then `h` (or `[/`) in help
- **THEN** the displayed page and its `Page n/N` indicator move next/previous
  and clamp at the first/last page

### Requirement: Help close restores prior mode
The system SHALL close help on `q`, `Esc`, or `F1`, restoring the exact
input mode and pane focus active before opening, with the footer legend
matching the actual bindings.

#### Scenario: Closing help returns to prior mode
- **WHEN** help is opened with `F1` from VISUAL mode and closed with `q`
- **THEN** the workspace is back in VISUAL mode on the previously focused pane

#### Scenario: :help ex-command
- **WHEN** the user runs `:help` (optionally `:help <page>`) from the command bar
- **THEN** the help overlay opens on the requested page (clamped) and closing
  it returns to NORMAL mode
