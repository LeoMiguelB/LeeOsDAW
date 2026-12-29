# playlist-arrangement Delta Specification

## ADDED Requirements

### Requirement: Interactive Transport Bar pattern selector and live pattern cycling
The system SHALL make the Transport Bar pattern indicator interactive for cycling live non-tombstoned patterns and managing patterns via a context menu, and provide matching Vim bindings (`]p`, `[p`, `gn`) and Fuzzy Palette entries.

#### Scenario: Cycling live patterns via Transport Bar click, wheel, or Vim bindings
- **WHEN** multiple live non-tombstoned patterns exist and the user left-clicks or scrolls the mouse wheel on the Transport Bar pattern selector, or presses `]p` / `[p` in Normal mode from any pane
- **THEN** the active pattern cycles forward or backward across live non-tombstoned patterns, wrapping cleanly without implicitly creating empty patterns

#### Scenario: Opening the Transport Bar pattern management menu
- **WHEN** the user right-clicks or Shift-clicks the Transport Bar pattern selector
- **THEN** a menu opens offering New Pattern (first free slot), Clone Pattern, Rename Pattern (prefilling `:patrename `), Delete Pattern (disabled when only one live pattern exists), and a direct jump list of all live patterns

#### Scenario: Creating a new empty pattern with Vim or Fuzzy Palette
- **WHEN** the user presses `gn` in Normal mode or selects New Pattern from the Transport Bar menu or Fuzzy Palette
- **THEN** the system allocates the lowest free or tombstoned pattern slot (up to the 64-pattern limit), switches to it as an undoable operation, and updates the Transport Bar indicator
