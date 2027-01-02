# Delta Spec: Exit Confirmation & Dirty-State Tracking

## ADDED Requirements

### Requirement: Project Dirty-State Tracking

`ProjectState` SHALL track whether the current project has unsaved modifications using a deterministic, headless boolean flag (`isDirty()`).

#### Scenario: Initial project is clean
- **GIVEN** a newly constructed `ProjectState`
- **WHEN** `isDirty()` is queried before any mutating command
- **THEN** it returns `false`

#### Scenario: Project mutation marks state dirty
- **GIVEN** a clean `ProjectState`
- **WHEN** a project-mutating command executes (e.g., `ToggleStep`, `SetBpm`, `SetPatternLength`, `AddChannel`, `TogglePianoRollNote`, `TogglePlaylistClip`, `CreateNewPattern`, `DeleteChannel`, `CloneChannel`, `MoveChannel`, or a committed undo transaction)
- **THEN** `isDirty()` returns `true`

#### Scenario: Non-mutating commands keep state clean
- **GIVEN** a clean `ProjectState`
- **WHEN** non-mutating commands execute (e.g., `MoveCursor`, `FocusPane`, `TogglePlay`, `TogglePianoRoll`, `ToggleBrowser`, `TogglePlaylist`, `OpenHelp`, `ShowStatusMessage`)
- **THEN** `isDirty()` remains `false`

#### Scenario: Successful save clears dirty state
- **GIVEN** a dirty `ProjectState`
- **WHEN** `saveToFile(path)` returns `res.ok == true`
- **THEN** `isDirty()` returns `false`

#### Scenario: Failed save preserves dirty state
- **GIVEN** a dirty `ProjectState`
- **WHEN** `saveToFile(path)` returns `res.ok == false`
- **THEN** `isDirty()` remains `true`

#### Scenario: Successful load clears dirty state
- **GIVEN** a dirty `ProjectState`
- **WHEN** `loadFromFile(path)` succeeds
- **THEN** `isDirty()` returns `false`

#### Scenario: Failed load preserves dirty state
- **GIVEN** a dirty `ProjectState`
- **WHEN** `loadFromFile(path)` fails
- **THEN** `isDirty()` remains `true`

---

### Requirement: Ex-Commands `:q`, `:q!`, and `:wq`

`CommandParser` SHALL parse `:q` / `:quit`, `:q!` / `:quit!`, and `:wq` with strict argument checking.

#### Scenario: Normal quit parses with `force = false`
- **WHEN** `CommandParser::parse(":q")` or `CommandParser::parse(":quit")` is called
- **THEN** it succeeds with `cmd::Quit{false}`

#### Scenario: Force quit parses with `force = true`
- **WHEN** `CommandParser::parse(":q!")` or `CommandParser::parse(":quit!")` is called
- **THEN** it succeeds with `cmd::Quit{true}`

#### Scenario: Write-and-quit parses as `cmd::WriteAndQuit`
- **WHEN** `CommandParser::parse(":wq")` is called
- **THEN** it succeeds with `cmd::WriteAndQuit{}`

#### Scenario: Extra arguments are rejected
- **WHEN** `CommandParser::parse(":q foo")`, `CommandParser::parse(":q! foo")`, or `CommandParser::parse(":wq foo")` is called
- **THEN** parsing fails with a usage error

---

### Requirement: Unified Quit Guard Across Exit Paths

Normal exit paths (`:q` / `:quit`, window close button, and `systemRequestedQuit()`) SHALL route through the same dirty-check flow.

#### Scenario: Clean project exits immediately
- **GIVEN** `state.isDirty() == false`
- **WHEN** `cmd::Quit{false}` is dispatched (via `:q`, window close, or `systemRequestedQuit()`)
- **THEN** `state.quitRequested()` becomes `true` and `exitConfirmationRequested()` remains `false`

#### Scenario: Dirty project requests confirmation
- **GIVEN** `state.isDirty() == true`
- **WHEN** `cmd::Quit{false}` is dispatched (via `:q`, window close, or `systemRequestedQuit()`)
- **THEN** `state.exitConfirmationRequested()` becomes `true` and `state.quitRequested()` remains `false`

#### Scenario: Force quit bypasses confirmation when dirty
- **GIVEN** `state.isDirty() == true`
- **WHEN** `cmd::Quit{true}` is dispatched (`:q!` / `:quit!`)
- **THEN** `state.quitRequested()` becomes `true` and `state.exitConfirmationRequested()` remains `false`

#### Scenario: `:wq` on saved project saves and quits on success
- **GIVEN** a dirty `ProjectState` with a valid `currentProjectPath_`
- **WHEN** `cmd::WriteAndQuit{}` is dispatched
- **THEN** `saveToFile(currentProjectPath_)` is called, `isDirty()` becomes `false`, and `quitRequested()` becomes `true`

#### Scenario: `:wq` stays open when save fails
- **GIVEN** a dirty `ProjectState` whose `currentProjectPath_` is unwritable
- **WHEN** `cmd::WriteAndQuit{}` is dispatched
- **THEN** `saveToFile` fails, `isDirty()` remains `true`, `quitRequested()` remains `false`, and `lastError()` is populated

#### Scenario: `:wq` on untitled project opens Save As and defers quit
- **GIVEN** a dirty `ProjectState` with an empty `currentProjectPath_`
- **WHEN** `cmd::WriteAndQuit{}` is dispatched
- **THEN** a `SaveProject` file dialog request is emitted and `quitRequested()` remains `false` until save succeeds; cancelling Save As aborts the quit and clears the pending quit flag

---

### Requirement: Keyboard-Accessible Exit Confirmation Modal

When confirmation is requested, an in-app modal (`InputMode::ExitConfirm`) SHALL offer three actions: **Save & Quit**, **Discard & Quit**, and **Cancel**.

#### Scenario: Keyboard navigation and selection
- **GIVEN** `ExitConfirmModel` is open
- **WHEN** `Left`/`Right`, `h`/`l`, `Up`/`Down`, `j`/`k`, `Tab`, or `Shift+Tab` is pressed
- **THEN** selection cycles deterministically across `SaveAndQuit`, `DiscardAndQuit`, and `Cancel`

#### Scenario: Confirming `Save & Quit`
- **WHEN** the user activates **Save & Quit** (via `Enter`, `Space`, `s`/`S`, or click)
- **THEN** the modal closes and executes `cmd::WriteAndQuit{}` (opening Save As if untitled, quitting only if save succeeds)

#### Scenario: Confirming `Discard & Quit`
- **WHEN** the user activates **Discard & Quit** (via `Enter`, `Space`, `d`/`D`, or click)
- **THEN** the modal closes and executes `cmd::Quit{true}`

#### Scenario: Cancelling
- **WHEN** the user presses `Esc`, `c`/`C`, or clicks **Cancel**
- **THEN** the modal closes, pending exit confirmation clears, and the user returns to the workspace without quitting

---

### Requirement: Unsaved Indicator in Window Title

The main window title SHALL display `*` when `ProjectState::isDirty()` is `true` and omit `*` when `false`.

#### Scenario: Title updates on dirty transitions
- **GIVEN** the window starts clean with no `*` in its title
- **WHEN** the project becomes dirty
- **THEN** the window title includes `*`
- **WHEN** the project is saved or loaded successfully
- **THEN** `*` is removed from the window title
