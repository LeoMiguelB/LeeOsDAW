## ADDED Requirements

### Requirement: Persistent Transport Bar REC toggle button and armed-insert badge
The system SHALL render a persistent, clickable `REC` toggle button and armed-insert badge (such as `ARM:I1`) in the Transport Bar. Clicking `REC` when idle SHALL start live armed recording into an auto-generated timestamped WAV file in a recordings directory (or report an error if no insert is armed), and clicking `REC` while recording SHALL stop and auto-import the take as a Playlist Audio clip.

#### Scenario: Starting and stopping a recording directly from the Transport Bar
- **WHEN** Insert 1 is armed (`:arm ins1` or via the Mixer strip context menu) and the user clicks the persistent `REC` button in the Transport Bar, lets audio run, and clicks `REC` again
- **THEN** the Transport Bar displays the armed badge (`ARM:I1`) before recording, highlights `REC` active while capturing to a unique timestamped WAV path, and stops and imports the take onto the Playlist on the second click

### Requirement: Non-blocking native OS Save dialog for `:export` without a path
The system SHALL launch a non-blocking native OS Save WAV file dialog whenever the user executes `:export` with no file path or `:export!` (optionally carrying a format suffix such as `32f` or `16b`), and upon confirmation SHALL run the deterministic offline WAV bounce to the chosen path while keeping `:export <path> [32f|16b]` unchanged.

#### Scenario: Exporting a WAV via the native OS Save dialog
- **WHEN** the user executes `:export` (or `:export! 16b`) and selects `/tmp/bounce.wav` in the native OS Save dialog
- **THEN** the audio callback continues undisturbed while the dialog is open, the offline exporter writes `/tmp/bounce.wav` in the selected format upon confirmation, and cancelling the dialog leaves project state unchanged
