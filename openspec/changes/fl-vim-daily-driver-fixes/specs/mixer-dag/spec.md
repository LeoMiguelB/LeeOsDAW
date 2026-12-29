# mixer-dag Delta Specification

## ADDED Requirements

### Requirement: Mixer 8-slot FX inspector and keyboard FX slot navigation
The system SHALL display an 8-slot FX inspector column on the right side of the Mixer pane for the focused strip (plugin name, bypass LED, crashed badge) supporting mouse clicks (select/open GUI, toggle bypass LED, right-click menu) and Mixer `Normal` mode keyboard bindings (`1`–`8` or `Ctrl-j`/`Ctrl-k` select slot, `b` bypass, `x` remove, `J`/`K` reorder down/up, `go` open GUI, `gr` reload).

#### Scenario: Selecting, bypassing, and reordering FX slots from the keyboard
- **WHEN** Insert 1 has two FX plugins (Slot 1 = Compressor, Slot 2 = Reverb) and the user focuses Insert 1 in the Mixer, presses `1`, presses `b`, and presses `J`
- **THEN** Slot 1 is selected, Compressor's bypass state toggles, and `J` swaps Compressor into Slot 2 (moving Reverb to Slot 1) while rebuilding and atomically swapping the audio plan

#### Scenario: Interacting with the 8-slot FX inspector by mouse
- **WHEN** the user clicks the bypass LED on FX Slot 1, left-clicks FX Slot 2, and right-clicks FX Slot 2 to remove it
- **THEN** Slot 1 toggles bypass, Slot 2 opens its plugin GUI, and Slot 2 is removed through the identical command mutation pipeline as keyboard bindings

### Requirement: Coalesced undo transactions for continuous mixer fader drags
The system SHALL coalesce continuous Mixer fader mouse drags into a single undo history entry by capturing one pre-drag snapshot when the drag begins, applying live gain updates without pushing intermediate snapshots while dragging, and committing a single undo entry when the drag ends.

#### Scenario: Undoing a continuous mixer fader drag in one step
- **WHEN** a user drags Insert 1's fader smoothly across 30 mouse-drag events from `0.0 dB` to `-12.0 dB` and releases the mouse button, then presses `u`
- **THEN** the `UndoStack` grows by exactly 1 entry for the entire drag gesture and a single undo restores Insert 1's fader directly to `0.0 dB`

## MODIFIED Requirements

### Requirement: Ordered effect plugin slots on mixer inserts and Master Bus
The system SHALL support attaching an ordered chain of up to 8 audio effect plugins (with per-slot bypass, reorder up/down, and remove controls) to any mixer insert strip (`1..16`) and the Master Bus inside the compiled DAG plan.

#### Scenario: Bypassing and reordering insert effects during live playback
- **WHEN** the user adds, bypasses, reorders, or removes an effect plugin on a mixer insert while audio playback is running
- **THEN** the UI thread compiles and atomically swaps a replacement audio plan with updated PDC delays, retiring the previous plan off the real-time thread without audio dropouts or heap allocations on the callback
