# channel-rack Delta Specification

## ADDED Requirements

### Requirement: Undoable channel deletion, cloning, and reordering
The system SHALL support deleting (`:delch [ch]`), cloning (`:clonech [ch]`), and reordering (`:movech <from> <to>`) channels as undoable operations while preserving step and Piano Roll data alignment across all patterns in the pattern bank and channel-targeted automation clips in the Playlist.

#### Scenario: Deleting a channel updates all patterns and clamps cursor
- **WHEN** a project has at least two channels and the user deletes a channel via `:delch` or the channel context menu
- **THEN** the channel is removed, all patterns' step bitmasks and Piano Roll clips shift cleanly to match the new channel indices, the audio engine deactivates the trailing channel slot, the cursor channel clamps within bounds, and pressing `u` restores the deleted channel across all patterns

#### Scenario: Refusing to delete the last remaining channel
- **WHEN** a project has only one channel and the user attempts to delete it
- **THEN** the system rejects the command with a clear error message and leaves project state, audio state, and undo history unchanged

#### Scenario: Cloning a channel duplicates settings, audio source, and pattern data
- **WHEN** the user clones a channel via `:clonech` or the channel context menu while below the maximum channel limit
- **THEN** a new channel is inserted immediately below the source with copied mix settings, routing, sample reference or freshly cloned instrument plugin instance, and duplicated step/Piano Roll data across all patterns

#### Scenario: Reordering a channel preserves data across all patterns
- **WHEN** the user moves a channel from one row index to another via `:movech <from> <to>` or Move Up / Move Down
- **THEN** the channel's metadata, sample/plugin source, and its step and Piano Roll data across every pattern move together to the destination index and undo restores the prior order

### Requirement: FL-style Channel Rack step drag painting, label audition, and context menu
The system SHALL separate per-row hit regions in the Channel Rack so step cells support left-drag painting and right-drag erasing with coalesced undo, channel labels support left-click audition and a full right-click channel context menu, and target insert badges support click and mouse-wheel cycling.

#### Scenario: Left-dragging across step cells paints steps with a single undo entry
- **WHEN** the user left-clicks an inactive step cell and drags horizontally across multiple steps on that row
- **THEN** every traversed step is painted active in one coalesced undo transaction so a single undo reverts the entire stroke

#### Scenario: Right-clicking and dragging across step cells erases steps without opening a menu
- **WHEN** the user right-clicks and drags across active step cells on a channel row
- **THEN** every traversed step is cleared off in one coalesced undo transaction and no popup menu is opened

#### Scenario: Left-clicking a channel label selects and auditions the channel
- **WHEN** the user left-clicks a channel's label area in the Channel Rack
- **THEN** focus syncs to that row in the Channel Rack and the channel triggers a brief pitched audition note with automatic release

#### Scenario: Right-clicking a channel label opens the full channel context menu
- **WHEN** the user right-clicks a channel's label area in the Channel Rack
- **THEN** a context menu opens offering Open Piano Roll, Load Sample, Fill each 2/4/8 steps, Clear Steps, Rename, Clone Channel, Move Up, Move Down, and Delete Channel

#### Scenario: Clicking or scrolling on the target insert badge cycles mixer routing
- **WHEN** the user left-clicks, right-clicks, or scrolls the mouse wheel over a channel's target insert badge (`M` or `I1..I16`)
- **THEN** the channel's target mixer insert increments or decrements cleanly without scrolling the Channel Rack vertically

### Requirement: Compact row sample filename and pitch indicator
The system SHALL display each channel's loaded sample filename stem (when no instrument plugin is hosted) and a compact semitone badge whenever the channel's `:pitch` offset is non-zero.

#### Scenario: Displaying sample stem and non-zero pitch offset on a channel row
- **WHEN** a sampler channel has a loaded audio file and a non-zero semitone pitch offset (such as `+2` or `-5`)
- **THEN** the Channel Rack row displays the sample's compact filename stem and the signed semitone badge (such as `+2st` or `-5st`)

### Requirement: Mini-preview guard for hidden step-grid edits
The system SHALL prevent silent step-grid edits when a Channel Rack row is displaying a Piano Roll mini-preview (authored Piano Roll notes present and Step View override disabled) and surface a non-blocking statusline hint.

#### Scenario: Pressing Insert or Fill on a mini-preview row
- **WHEN** the Channel Rack cursor is on a channel displaying its Piano Roll mini-preview and the user presses `i`, `F`, or `gF` in Normal mode
- **THEN** the workspace stays in Normal mode, leaves hidden steps unmodified, and shows a statusline hint instructing the user to press `Enter` for Piano Roll or `gv` for Step View
