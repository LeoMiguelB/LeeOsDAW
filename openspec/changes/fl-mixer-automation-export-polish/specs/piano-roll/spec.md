## ADDED Requirements

### Requirement: Toggleable Piano Roll Ghost Notes from other channels
The system SHALL render faint, non-editable ghost notes belonging to other channels in the active pattern behind the active channel's notes in the Piano Roll. Ghost notes SHALL be enabled by default and toggleable via Normal-mode `gG` or `:ghost [on|off|toggle]` without colliding with existing `gg` top-motion or note-editing interactions.

#### Scenario: Composing a bassline against chord ghost notes and toggling visibility
- **WHEN** Channel 1 contains a Piano Roll chord progression and the user opens Channel 2 in the Piano Roll
- **THEN** Channel 1's notes appear faintly behind Channel 2's grid and cannot be selected or deleted by clicking on them, and pressing `gG` or running `:ghost off` hides them while `:ghost on` restores them

### Requirement: Interactive Piano Roll bottom Velocity Stalk Lane
The system SHALL render a bottom velocity stalk lane horizontally aligned with the Piano Roll time viewport displaying a vertical velocity stalk for each authored note on the active channel. Clicking or dragging a stalk vertically SHALL set that note's velocity across `[0.01, 1.0]` via an undoable command coalesced into a single undo transaction per drag gesture.

#### Scenario: Adjusting a note's velocity via the velocity stalk lane
- **WHEN** the user drags a note's velocity stalk in the bottom lane from `0.85` down to `0.35` and releases the mouse
- **THEN** the note's velocity updates immediately in the model and audio schedule, the stalk height and Piano Roll note shading reflect `0.35`, and a single `u` restores the note's velocity to `0.85`
