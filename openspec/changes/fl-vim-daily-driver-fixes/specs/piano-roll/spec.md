# piano-roll Delta Specification

## ADDED Requirements

### Requirement: Piano Roll note audition on placement, transpose, and key-strip click
The system SHALL audition the active channel's sound generator with a brief timed live note trigger (`NoteOn` followed by automatic `NoteOff`) whenever the user places a note in the Piano Roll, transposes a note or selection, or clicks a pitch row on the left piano key strip.

#### Scenario: Auditioning a pitch by clicking the Piano Roll key strip
- **WHEN** the user clicks `G4` (MIDI 67) on the left piano key strip of the Piano Roll
- **THEN** the system triggers a live `NoteOn` for MIDI 67 on the active channel and automatically schedules a matching `NoteOff` after the brief audition duration without leaving stuck notes

#### Scenario: Auditioning when placing or transposing a note
- **WHEN** the user places a new note at `E4` or transposes a note up by 1 semitone to `F4`
- **THEN** the active channel audibly previews the resulting pitch (`E4` or `F4`) with automatic release

### Requirement: Piano Roll vertical/horizontal viewport scrolling, horizontal zoom, and ruler playhead seeking
The system SHALL support vertical pitch scrolling (`Wheel`), horizontal timeline scrolling (`Shift+Wheel`), horizontal timeline zoom (`Ctrl+Wheel`), automatic viewport follow for cursor pitch and tick, and a clickable bar/beat ruler at the top of the Piano Roll that seeks the transport playhead to the clicked snapped tick.

#### Scenario: Zooming and scrolling a 64-step pattern in Piano Roll
- **WHEN** a pattern has 64 steps and the user zooms in horizontally with `Ctrl+Wheel` and scrolls horizontally with `Shift+Wheel`
- **THEN** the Piano Roll renders the zoomed tick window cleanly, maps mouse clicks/drags accurately within the visible tick range, and scrolls automatically when keyboard motions move past the visible edges

#### Scenario: Clicking the Piano Roll ruler to seek playhead
- **WHEN** the user clicks Beat 3 on the Piano Roll bar/beat ruler
- **THEN** the system dispatches a playhead seek command to Beat 3 (`2 * 960` ticks) and updates the playhead position

## MODIFIED Requirements

### Requirement: Modal Vim Piano Roll editing and Visual Block operators
The system SHALL allow navigating Piano Roll pitch and time grids (`h`/`l`/`j`/`k`, `0`/`^`/`$`, `gg`/`G`), switching channels (`]c`/`[c`), seeking and playing from cursor (`g<Space>`), overlap-deleting with `x`, single-note `NORMAL` transpose (`[count]K`/`J`), and applying `VISUAL` operators (yank, delete, paste, stay-in-`VISUAL` `[count]K`/`J`/`Ctrl-k`/`Ctrl-j` transpose, `-`/`=` velocity nudge, `<`/`>` resize, and `Q` quantize).

#### Scenario: Selecting, transposing, and repeating a melodic phrase
- **WHEN** the user selects a 1-bar chord progression in Visual mode inside the Piano Roll, transposes it up by 5 semitones, yanks it, and executes a counted paste (`2p`)
- **THEN** the original and pasted phrases reflect the transposed pitches at exact 960 PPQN offsets without corrupting surrounding notes

#### Scenario: Repeated Visual transpose and velocity nudge without leaving Visual mode
- **WHEN** the user selects a 1-bar chord in Piano Roll `VISUAL` mode, presses `3K`, then `K`, then `2=`
- **THEN** the workspace remains in `VISUAL` mode throughout, all selected notes transpose up 4 semitones total (updating the visual selection pitch bounds), and their velocities increase by `+0.10`

#### Scenario: Deleting a sustained note with x from its middle
- **WHEN** a 1-bar note starts at tick 0 on `C4` and the user places the Piano Roll cursor at tick 960 on `C4` in `Normal` mode and presses `x`
- **THEN** the overlapping `C4` note is deleted

#### Scenario: Switching channels inside Piano Roll with ]c and [c
- **WHEN** Piano Roll is focused on Channel 1 and the user presses `]c` then `[c`
- **THEN** the active Piano Roll channel advances to Channel 2 and then returns to Channel 1 while keeping Piano Roll focused

### Requirement: Piano Roll mouse click and drag parity
The system SHALL allow users to draw (left-click empty grid), right-click delete (right-click existing note), move by dragging the note body (pitch + snapped tick), resize by dragging the right edge (`6 px` hit zone), and audition via the left key strip through the identical command mutation pipeline used by keyboard editing.

#### Scenario: Drawing and resizing a note with the mouse
- **WHEN** a user clicks to add a note and drags its right edge to extend its duration in the Piano Roll
- **THEN** the action dispatches typed project commands producing identical model and audio-engine state to the equivalent keyboard commands

#### Scenario: Moving and resizing a note with mouse drags
- **WHEN** a user drags an existing note's body right by 2 grid snaps and up by 3 semitones, then drags its right edge (`6 px` hit zone) right by 2 grid snaps
- **THEN** the note moves to the exact snapped tick and new pitch via a single move command and extends its duration via a resize command matching equivalent keyboard commands

#### Scenario: Right-clicking an existing note to delete it
- **WHEN** a user right-clicks anywhere on an existing note in the Piano Roll
- **THEN** that note is deleted cleanly without placing a new note
