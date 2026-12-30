## MODIFIED Requirements

### Requirement: Multi-pane docking with Piano Roll, Browser, and Fuzzy Palette overlay
The system SHALL extend the single-window tiled workspace with toggleable/docked Piano Roll and Sample/Plugin Browser panes reachable via `Ctrl-w` directional focus and Ex commands, plus a modal `/` Selector Window (Fuzzy Palette) overlay that captures keyboard input without leaking keys to underlying panes.

#### Scenario: Switching between Channel Rack, Piano Roll, Browser, and Mixer via keyboard
- **WHEN** the user opens the Piano Roll for the focused channel or toggles the Browser pane and navigates with `Ctrl-w` motions
- **THEN** focus highlights the active docked pane cleanly without spawning unmanaged floating tool windows

## ADDED Requirements

### Requirement: Keyboard-centric Selector Window with shortcut hints and filter tabs
The system SHALL present the floating `/` and `a` picker as a keyboard-centric Selector Window featuring a context title header, right-aligned shortcut or format hint pills on every row, a scrollable list supporting keyboard and mouse-wheel navigation, `Tab` filter tab cycling in general mode, a footer keybind legend, and an actionable hint when no plugins are installed.

#### Scenario: Navigating and scrolling the Selector Window by keyboard
- **WHEN** the user opens the Selector Window with more matching rows than fit in the visible viewport and presses `Ctrl-j`, `Ctrl-k`, `Ctrl-n`, `Ctrl-p`, `Up`, `Down`, `Ctrl-d`, or `Ctrl-u`
- **THEN** selection moves by one row or half a page respectively, the viewport scroll offset automatically follows the selected row, and pressing `Enter` activates the highlighted item

#### Scenario: Cycling filter tabs in the general Selector Window
- **WHEN** the user opens the general Selector Window via `/` and presses `Tab`
- **THEN** the active filter tab cycles through `All`, `Effects`, `Instruments`, and `Actions`, updating the displayed results and resetting selection cleanly

#### Scenario: Viewing right-aligned shortcut hints and context header
- **WHEN** the user opens the Selector Window generally (`/`), for Mixer FX (`a` on Mixer), or for Channel Rack instruments (`a` on Channel Rack)
- **THEN** the header shows the active target context, every row displays its right-aligned keybind or format pill (such as `[Space]`, `[ga]`, `[:paths]`, `[CLAP]`, `[VST3]`, `[LV2]`), and the footer displays the navigation keybind legend

#### Scenario: Showing actionable guidance when no plugins are available
- **WHEN** the user opens the Selector Window in Effects-only or Instruments-only mode and no matching plugins exist in the catalog
- **THEN** the Selector Window displays the message `"No plugins found — run :paths or :scan! to add plugin folders"`

### Requirement: Inline keybind hints in workspace context menus
The system SHALL display inline keyboard shortcut or Ex-command hints directly alongside corresponding action labels in context menus across the Mixer FX slots, Channel Rack channel labels, Transport Bar pattern selector, and Playlist audio clips.

#### Scenario: Opening a context menu in Mixer, Channel Rack, Transport Bar, or Playlist
- **WHEN** the user opens the right-click context menu on a Mixer FX slot, a Channel Rack channel label, the Transport Bar pattern selector, or a Playlist audio clip
- **THEN** menu items with keyboard or Ex-command equivalents display their inline shortcut hint (such as `(a)`, `(go)`, `(b)`, `(K)`, `(J)`, `(x)`, `(gp)`, `(gf)`, `(F)`, `(R)`, `(:clonech)`, `(:delch)`, `(gn)`, `(:patclone)`, `(:patrename)`, `(:patdel)`, `(T)`, `(:fit)`, `(:cliproute)`, `(:clipgain)`)

### Requirement: Extended persistent movement speed multiplier across Normal, Visual, and Playlist Grab modes
The system SHALL cycle the persistent movement speed multiplier through `1x -> 4x -> 8x -> 12x -> 24x -> 1x` when `f` is pressed in Normal, Visual, or Playlist Grab mode, scale directional cursor/grab/fader motions by the active multiplier, preserve momentary `Alt+h/j/k/l` acceleration, and display the active multiplier badge in the statusline whenever greater than `1x`.

#### Scenario: Cycling speed multiplier tiers with f across Normal, Visual, and Playlist Grab modes
- **WHEN** the user presses `f` repeatedly in Normal, Visual, or Playlist Grab mode
- **THEN** the persistent speed multiplier advances through `4x`, `8x`, `12x`, `24x`, and wraps back to `1x`, and the statusline displays `SPD 4x`, `SPD 8x`, `SPD 12x`, or `SPD 24x` while greater than `1x`

#### Scenario: Scaling Visual selection motions with the active speed multiplier
- **WHEN** the user is in Visual mode with speed multiplier set to `12x` or `24x` (or holds `Alt` with a directional key) and presses `h`, `l`, `j`, or `k`
- **THEN** the Visual selection endpoint advances by the active effective multiplier (`std::max(4, speedMultiplier)` when `Alt` is held, otherwise `speedMultiplier`) consistently with Normal mode
