# playlist-arrangement Specification

## Purpose

Provides a multi-pattern bank and a decoupled 960 PPQN Song-mode Playlist timeline hosting Pattern clips, in-RAM Audio clips, and breakpoint Automation clips with Pattern vs. Song transport switching.

## Requirements

### Requirement: Multi-pattern bank and Pattern vs. Song transport modes
The system SHALL maintain a bank of independent named patterns (each storing per-channel step bitmasks and 960 PPQN Piano Roll note clips) and support switching transport playback cleanly between Pattern mode (looping the active pattern) and Song mode (evaluating the Playlist timeline).

#### Scenario: Switching patterns and arranging them into Song mode
- **WHEN** the user creates Pattern 1 (drums) and Pattern 2 (drums + bass), places both on the Playlist timeline, switches transport to Song mode, and starts playback
- **THEN** the engine plays Pattern 1 followed by Pattern 2 at their exact 960 PPQN song positions without clicking or dropping audio

### Requirement: Playlist Pattern clips and in-RAM Audio clips
The system SHALL allow placing, moving, trimming, slicing, muting, and deleting Pattern clips and in-RAM Audio clips on any Playlist track with independent clip start tick, duration, audio source offset, gain, and mixer insert routing.

#### Scenario: Playing overlapping Pattern and Audio clips on the Playlist
- **WHEN** Track 1 plays a Pattern clip while Track 2 plays a trimmed in-RAM Audio clip routed to Insert 05
- **THEN** both clips render concurrently in sample-accurate sync through their respective mixer inserts with zero real-time heap allocations

### Requirement: Breakpoint Automation clips
The system SHALL support Automation clips on Playlist tracks containing time-ordered piecewise-linear control points (`0.0..1.0`) targeting mixer insert volume, mixer pan, or hosted plugin parameters, evaluating smooth per-block/per-sample updates during Song playback.

#### Scenario: Automating a mixer fader and plugin parameter across a 4-bar sweep
- **WHEN** an Automation clip ramps a target parameter from `0.0` at bar 1 to `1.0` at bar 5 during Song playback
- **THEN** the audio engine smoothly interpolates the target parameter along the automation curve without zipper noise or real-time allocations

### Requirement: Playlist modal Vim and mouse parity
The system SHALL allow users to navigate tracks and bars, place/slice/trim/mute/delete clips, and apply Visual selection yank/paste/delete operators in the Playlist using either modal Vim keystrokes or mouse clicks/drags through the same command pipeline.

#### Scenario: Yanking and repeating a 4-bar arrangement section
- **WHEN** the user selects clips across tracks in Playlist Visual mode, yanks them, moves the cursor forward 4 bars, and executes a counted paste (`2p`)
- **THEN** all selected Pattern, Audio, and Automation clips duplicate at exact 960 PPQN offsets matching equivalent mouse duplication
