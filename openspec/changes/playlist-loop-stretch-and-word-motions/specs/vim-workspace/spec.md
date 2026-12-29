## ADDED Requirements

### Requirement: Counted musical-token and grid-chunk word motions
The system SHALL support counted Vim word motions in both Normal and Visual modes (extending Visual selection): lowercase `w`/`b`/`e` SHALL jump by musical tokens (with grid fallback when no further token lies in that direction), and uppercase `W`/`B` SHALL jump by fixed grid chunks across Channel Rack, Piano Roll, Playlist, Browser, and Mixer, while keeping bare `b` in Mixer bound to FX slot bypass.

#### Scenario: Channel Rack token and beat-chunk motions
- **WHEN** the Channel Rack is focused in Normal or Visual mode and the user presses `[count]w`, `[count]b`, `[count]e`, `[count]W`, or `[count]B`
- **THEN** `w`/`b` jump to the next/previous active step (falling back to 4-step beat boundaries), `e` jumps to the end of the current or next contiguous active step run (falling back to beat end), and `W`/`B` jump by 1 beat (4 steps)

#### Scenario: Piano Roll note-token and bar-chunk motions with pitch snapping
- **WHEN** the Piano Roll is focused in Normal or Visual mode and the user presses `[count]w`, `[count]b`, `[count]e`, `[count]W`, or `[count]B`
- **THEN** `w`/`b` jump to the start of the next/previous note on the current channel and snap cursor pitch to the landed note (falling back to next/previous bar), `e` jumps to the clamped end tick of the current/next note and snaps cursor pitch, and `W`/`B` jump by 1 bar (`3840` ticks)

#### Scenario: Playlist clip-token and 4-bar-chunk motions
- **WHEN** the Playlist is focused in Normal or Visual mode and the user presses `[count]w`, `[count]b`, `[count]e`, `[count]W`, or `[count]B`
- **THEN** `w`/`b` jump to the start of the next/previous clip on the current track (falling back to next/previous bar), `e` jumps to the end of the current/next clip on the current track, and `W`/`B` jump by 4 bars (`4 * kTicksPerBar`)

#### Scenario: Browser 5-row jumps and Mixer FX bypass preservation
- **WHEN** the Browser is focused and the user presses `w`/`b`, or the Mixer is focused and the user presses `b` versus `w`/`W`/`B`
- **THEN** Browser `w`/`b` jump by 5 rows, Mixer bare `b` toggles FX slot bypass, and Mixer `w`/`W`/`B` jump by 4 strips

## MODIFIED Requirements

### Requirement: Phase 3 arrangement, stretch, send, recording, and export Ex-commands
The system SHALL parse and execute Ex-commands for multi-pattern switching (`:pat <n>`), transport mode (`:mode pat|song`), Playlist clips (`:clip`, `:auto`), Stretch settings (`:stretch`, `:fit <bars>`), parallel sends and sidechain (`:send`, `:sidechain`), armed recording (`:arm`, `:rec`), and offline WAV bounce (`:export <path> [32f|16b]`).

#### Scenario: Exporting and configuring sends from the Command Bar
- **WHEN** the user runs `:send ins1 ins5 -6 post` followed by `:export /tmp/track.wav 32f`
- **THEN** the system updates the mixer DAG with the parallel send, bounces the track offline to a valid 32-bit float WAV file, and reports completion in the statusline

#### Scenario: Fitting an Audio clip to an exact bar count from the Command Bar
- **WHEN** the Playlist cursor is on an Audio clip and the user runs `:fit 2.5`
- **THEN** the system stretches the Audio clip to exactly 2.5 bars (clamped to `[0.25x, 4.0x]` stretch ratio limits) with pitch-preserving STFT stretch and automatic `originalBpm` locking
