## ADDED Requirements

### Requirement: Pre-filtered FX and Instrument plugin picker entry points
The system SHALL allow users to open the floating Fuzzy Palette pre-filtered to either **Effect** plugins (from the Mixer) or **Instrument** plugins (from the Channel Rack), displaying plugin format badges (`CLAP`, `VST3`, `LV2`) alongside each plugin entry and applying the chosen plugin directly to the focused target.

#### Scenario: Clicking an empty FX slot in the Mixer opens the Effect plugin picker
- **GIVEN** a Mixer insert strip (or Master Bus) is selected and FX slot `k` is empty
- **WHEN** the user left-clicks FX slot `k` in the Mixer FX inspector
- **THEN** the floating Fuzzy Palette opens pre-filtered to Effect plugins only, showing each plugin's format badge (`CLAP`, `VST3`, or `LV2`)
- **AND** confirming a selection appends that Effect plugin to the focused Mixer strip and closes the palette

#### Scenario: Right-clicking any FX slot offers Add FX Plugin
- **GIVEN** the Mixer FX inspector is visible on the selected strip
- **WHEN** the user right-clicks any FX slot (occupied or empty) and chooses **Add FX Plugin...**
- **THEN** the floating Fuzzy Palette opens pre-filtered to Effect plugins only
- **AND** confirming a selection appends that Effect plugin to the focused Mixer strip

#### Scenario: Pressing `a` or `Enter` on an empty FX slot in Mixer Normal mode opens the Effect plugin picker
- **GIVEN** keyboard focus is on the Mixer pane in Normal mode
- **WHEN** the user presses `a`, OR presses `Enter` while the selected FX slot cursor points to an empty slot
- **THEN** the floating Fuzzy Palette opens pre-filtered to Effect plugins only
- **AND** pressing `Enter` while the selected FX slot cursor points to an occupied slot opens that plugin's editor instead of the picker

#### Scenario: Pressing `a` or right-clicking a Channel Rack label opens the Instrument plugin picker
- **GIVEN** keyboard focus is on the Channel Rack pane in Normal mode (or the user right-clicks a channel label and selects **Load Instrument Plugin...**)
- **WHEN** the user triggers the Instrument plugin picker
- **THEN** the floating Fuzzy Palette opens pre-filtered to Instrument plugins only, showing each plugin's format badge (`CLAP`, `VST3`, or `LV2`)
- **AND** confirming a selection loads the chosen Instrument plugin onto the focused channel (or appends a new channel and loads it there if the rack is empty)
