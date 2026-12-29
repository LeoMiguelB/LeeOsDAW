## ADDED Requirements

### Requirement: Undoable mixer send and route removal (`:rmsend`)
The system SHALL provide an undoable `:rmsend <insU> <insV|master>` command and matching Mixer strip menu action that remove edges from `<insU>` to `<insV|master>` and recompile the mixer DAG atomically. Removing a non-Master edge that leaves an insert with no audio outputs SHALL restore a default `0 dB` Master route, while attempting to remove an insert's sole Master route SHALL be rejected with an error.

#### Scenario: Removing a parallel reverb send and undoing it
- **WHEN** Insert 1 has a post-fader send to Insert 5 and the user executes `:rmsend ins1 ins5`
- **THEN** the send edge from Insert 1 to Insert 5 is removed, the mixer DAG recompiles without clicks or real-time allocations, the send badge on Insert 1 updates immediately, and pressing `u` restores the send

#### Scenario: Guarding against disconnecting an insert's sole route to Master
- **WHEN** Insert 2 only routes to Master and the user executes `:rmsend ins2 master`
- **THEN** the system preserves the Insert 2 -> Master route and reports an error indicating the sole Master route cannot be removed

### Requirement: Interactive pan bar dragging and double-click / Alt+click resets
The system SHALL allow dragging any Mixer strip's pan bar horizontally across `[-1.0, +1.0]` as a single coalesced undo transaction, and SHALL allow double-clicking or `Alt+clicking` a strip's fader (resetting to `0.0 dB`) or pan bar (resetting to `0.0` center) as an undoable edit.

#### Scenario: Dragging pan and resetting fader and pan with Alt+click or double-click
- **WHEN** the user drags Insert 1's pan bar rightward, presses `u`, and later `Alt+clicks` or double-clicks an attenuated fader and panned strip
- **THEN** the pan drag coalesces into one undo step, and `Alt+click` or double-click resets the fader to `0.0 dB` and pan to `0.0` center as undoable commands

### Requirement: Mixer strip arm/routing/send badges, context menu, and horizontal scrolling
Each Mixer strip SHALL display a red armed-recording dot when armed, compact routing/send/sidechain badges (`->I<n>`, `S:<count>`, `SC`), and a right-click context menu for arming/disarming, creating Gain/Pan automation clips, and removing sends. When the Mixer pane is too narrow to fit all 17 strips alongside the 8-slot FX inspector, the strip area SHALL scroll horizontally via mouse wheel and auto-follow the mixer cursor.

#### Scenario: Scrolling mixer strips in a narrow window
- **WHEN** the Mixer pane is resized narrow enough that all 17 strips cannot fit at minimum readable width alongside the FX inspector and the user moves the mixer cursor to Insert 16 or scrolls the mouse wheel over the strip area
- **THEN** the visible strip window scrolls horizontally so Insert 16 is rendered and interactive without overlapping the 8-slot FX inspector
