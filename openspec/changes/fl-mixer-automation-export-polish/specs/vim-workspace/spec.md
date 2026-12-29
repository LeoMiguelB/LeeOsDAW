## ADDED Requirements

### Requirement: CommandBar `Up`/`Down` command history with draft preservation
The system SHALL record executed `:` CommandBar strings in a bounded history buffer (up to 64 entries, suppressing consecutive identical entries) and SHALL allow browsing previous commands with `Up` and `Down` arrow keys while in `CommandBar` mode. Navigating upward from a partially typed command SHALL preserve the draft text so navigating back down past the newest history entry restores the draft intact.

#### Scenario: Recalling prior Ex-commands and returning to an in-progress draft
- **WHEN** the user executes `:bpm 128` then `:mode song`, opens `:`, types `vol 1`, presses `Up` twice, and then presses `Down` twice
- **THEN** the first `Up` shows `mode song`, the second `Up` shows `bpm 128`, the first `Down` returns to `mode song`, and the second `Down` restores the draft `vol 1`

## MODIFIED Requirements

### Requirement: Phase 3 arrangement, stretch, send, recording, and export Ex-commands
The system SHALL parse and execute Ex-commands for patterns (`:pat`), transport (`:mode`), Playlist clips (`:clip`, `:auto`, `:cliproute`, `:clipgain`), Stretch (`:stretch`), sends and sidechain (`:send`, `:sidechain`, `:rmsend`), armed recording (`:arm`, `:rec`), Piano Roll ghost notes (`:ghost`), native-dialog save/open/export variants (`:w!`, `:e`, `:e!`, `:export`, `:export!`), and offline WAV bounce (`:export <path> [32f|16b]`).

#### Scenario: Exporting and configuring sends from the Command Bar
- **WHEN** the user runs `:send ins1 ins5 -6 post`, `:rmsend ins1 ins5`, and `:export /tmp/track.wav 32f`
- **THEN** the system updates the mixer DAG for each send mutation, bounces the track offline to a valid 32-bit float WAV file, and reports completion in the statusline

#### Scenario: Targeting the cursor Audio clip and toggling Ghost Notes via Ex-commands
- **WHEN** the Playlist cursor rests on an Audio clip and the user runs `:cliproute ins3`, `:clipgain -2.5`, `:stretch on 1.5`, and `:ghost toggle`
- **THEN** the targeted Audio clip updates its mixer insert, gain, and stretch parameters, and Piano Roll ghost-note visibility toggles cleanly
