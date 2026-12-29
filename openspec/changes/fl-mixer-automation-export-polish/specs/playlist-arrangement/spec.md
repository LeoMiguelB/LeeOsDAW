## ADDED Requirements

### Requirement: Audio clip inspection readout and clip-level routing, gain, and cursor-targeted stretch editing
The system SHALL display `#<id>`, routing (`M` or `I1..I16`), non-zero gain dB, and stretch status in the Playlist header for the cursor clip, plus `#<id> [M|I<n>]` on Audio clip labels. The system SHALL support undoable `:cliproute`, `:clipgain`, and cursor-targeted `:stretch` (targeting the cursor Audio clip when `<clipId>` is omitted) plus an Audio clip right-click menu while preserving `<`/`>` clip resizing.

#### Scenario: Inspecting and re-routing an Audio clip under the Playlist cursor
- **WHEN** the Playlist cursor rests on Audio clip `#4` routed to Master and the user executes `:cliproute ins5` followed by `:clipgain -3.5` and `:stretch on 1.25 2`
- **THEN** clip `#4` routes to Insert 5 with `-3.5 dB` gain and enabled stretch (`1.25x`, `+2` st), the Playlist header and clip label display `#4`, `I5`, `-3.5 dB`, and stretch metadata, and pressing `u` undoes each mutation in reverse order

#### Scenario: Preserving explicit clip ID syntax for `:stretch`, `:cliproute`, and `:clipgain`
- **WHEN** the user executes `:stretch 4 off`, `:cliproute 4 master`, or `:clipgain 4 0` with an explicit clip ID while the Playlist cursor is elsewhere
- **THEN** the command mutates Audio clip `#4` directly and reports an error without mutating state if the target ID does not refer to an Audio clip

### Requirement: Interactive Automation clip curve rendering and breakpoint editing
The system SHALL render piecewise-linear envelope curves and draggable breakpoint nodes inside Playlist Automation clips and SHALL support undoable breakpoint editing: dragging a node (clamped to clip bounds and `[0.0, 1.0]`) as a single coalesced undo transaction, right-clicking empty clip space to insert a breakpoint, and right-clicking an interior breakpoint to delete it while preserving valid endpoints.

#### Scenario: Inserting, dragging, and deleting Automation clip breakpoints
- **WHEN** the user right-clicks the midpoint of a 4-bar Automation clip to insert a breakpoint, drags it to value `0.25`, and then presses `u`
- **THEN** the rendered envelope updates continuously during the drag, the audio engine evaluates the edited curve in Song mode, a single `u` reverts the entire drag gesture back to the pre-drag breakpoint position, and right-clicking an interior breakpoint deletes it cleanly

### Requirement: Creating Automation clips directly from Mixer controls
The system SHALL provide "Create Automation Clip (Gain)" and "Create Automation Clip (Pan)" actions in the Mixer strip right-click menu that insert an undoable 4-bar flat Automation clip initialized to the strip's current normalized gain or pan on the first open Playlist track (starting at Bar 1, or the Playlist cursor bar when the Playlist is visible), opening the Playlist pane if currently hidden.

#### Scenario: Creating a Gain automation clip from Insert 3
- **WHEN** Insert 3 is set to `-6.0 dB` and the user chooses "Create Automation Clip (Gain)" from Insert 3's right-click menu while the Playlist is hidden
- **THEN** the Playlist pane opens, a 4-bar Gain Automation clip targeting Insert 3 with endpoints initialized to Insert 3's normalized gain is placed on an open Playlist track, and pressing `u` removes the newly created clip
