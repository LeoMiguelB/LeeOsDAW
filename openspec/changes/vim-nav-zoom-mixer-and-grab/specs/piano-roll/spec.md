# piano-roll Delta Specification

## MODIFIED Requirements

### Requirement: Modal Vim Piano Roll editing and Visual Block operators
The system SHALL allow users to navigate pitch and time grids in the Piano Roll using counted Vim motions (including `H`/`L` beat jumps, `Ctrl-d`/`Ctrl-u` octave jumps, and Visual-mode `g`-prefix commands), zoom the viewport via keyboard (`z`-prefix and `Ctrl-=/+/- /0`), insert/delete/resize notes, adjust note velocity, toggle Slide status, and apply Visual Block selection operators (yank, delete, counted paste, semitone/octave transpose, and grid quantize).

#### Scenario: Selecting, transposing, and repeating a melodic phrase
- **WHEN** the user selects a 1-bar chord progression in Visual mode inside the Piano Roll, transposes it up by 5 semitones, yanks it, and executes a counted paste (`2p`)
- **THEN** the original and pasted phrases reflect the transposed pitches at exact 960 PPQN offsets without corrupting surrounding notes

#### Scenario: Navigating Piano Roll by beats and octaves with H/L and Ctrl-d/Ctrl-u
- **WHEN** the Piano Roll is focused in Normal or Visual mode and the user enters `2L` followed by `Ctrl-u`
- **THEN** the cursor advances horizontally by 2 beats (`1920` ticks) and moves vertically up by 1 octave (`+12` semitones), clamping cleanly to pattern and MIDI pitch (`0..127`) bounds and extending any active Visual selection

#### Scenario: Re-snapping Piano Roll cursor when switching grid snap
- **WHEN** the Piano Roll cursor rests at an off-grid tick and the user switches grid snap to `1/4` (`960` ticks) via `gs` or `:snap 1/4`
- **THEN** `noteTick` rounds to the nearest `960`-tick grid line, clamps to the valid pattern tick range, and updates the Visual selection endpoint if Visual mode is active
