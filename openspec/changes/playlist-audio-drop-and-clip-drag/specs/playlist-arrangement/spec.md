# Spec Delta

## ADDED Requirements

### Requirement: Async audio clip decoding with Master default routing and waveforms
The system SHALL insert Playlist audio clips asynchronously off the UI thread using a placeholder clip with a stable clip ID, route omitted insert targets to `Master` (`0`) by default while honoring explicit inserts, and render normalized 64-bin waveform peaks inside the clip once decoding completes.

#### Scenario: Dropping or adding an audio clip without specifying an insert
- **WHEN** an audio clip is added via drop, Sample Picker, or `:clip audio <track> <bar> <path>` with no insert argument
- **THEN** a placeholder clip appears immediately at the target track and tick routed to `Master` (`0`), background decoding resolves its duration, sample data, and 64-bin waveform peaks, and the Playlist displays the waveform

#### Scenario: Explicit insert routing is preserved
- **WHEN** `:clip audio <track> <bar> <path> ins5` is executed
- **THEN** the clip routes through `ins5` once decoded and leaves other routing unchanged

#### Scenario: Decode failure cleans up placeholder
- **WHEN** an added audio clip points to a missing, unreadable, or unsupported audio file
- **THEN** the placeholder clip is removed after the background decode fails, an error message appears in the statusline, and existing clips stay intact

### Requirement: Mouse drag-to-move for existing Playlist clips
The system SHALL allow dragging any existing Pattern, Audio, or Automation clip across Playlist tracks and snap-aligned timeline positions with grab-offset preservation and a ghost preview, dispatching an undoable move command on release while leaving pure clicks non-destructive.

#### Scenario: Dragging an existing clip to another track and bar
- **WHEN** the user presses on an existing clip, drags beyond the drag threshold across tracks or ticks, and releases
- **THEN** a snap-aligned ghost preview follows the cursor preserving grab offset, releasing moves the clip to the snapped track and start tick (keeping its ID and duration), and undo restores the prior position

#### Scenario: Clicking a clip without dragging does not delete it
- **WHEN** the user clicks on an existing clip without dragging past the threshold
- **THEN** the Playlist gains focus and moves the cursor to the clicked slot without deleting or moving the clip

### Requirement: Drag-and-drop audio files onto Playlist tracks
The system SHALL accept external OS audio file drops and internal Browser audio file drags onto the Playlist, showing a snap-aligned ghost preview while hovering, filtering out unsupported file extensions, and stacking multiple dropped files across consecutive tracks.

#### Scenario: Dropping multiple audio files onto a Playlist slot
- **WHEN** two supported audio files (`.wav`, `.flac`, `.aiff`, `.aif`, `.ogg`) are dragged and dropped onto Track 2 at Bar 3 alongside a `.txt` file
- **THEN** the `.txt` file is ignored, Track 2 receives the first audio clip at Bar 3, Track 3 receives the second audio clip at Bar 3, and both decode asynchronously routed to `Master` (`0`)

#### Scenario: Hovering over Playlist shows snap-aligned ghost preview
- **WHEN** audio files are dragged over the Playlist grid
- **THEN** a ghost clip preview snaps to the active Playlist grid snap at the hovered track and tick before drop
