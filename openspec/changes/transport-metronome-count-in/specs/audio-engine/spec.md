## ADDED Requirements

### Requirement: Count-in pre-roll before transport start

The system SHALL, when the effective count-in bars value is N > 0
(metronome enabled and `:countin N`), advance the transport clock through N
pre-roll bars before pattern/song playback begins at the transport start
position. During pre-roll the clock SHALL emit step-crossing events on every
beat (one click per beat at 4/4 via the metronome click path, downbeat
accented by the normal metronome rule) and SHALL NOT trigger pattern/song
voices, Playlist audio clips, or automation for ticks before the start
position. Live MIDI input SHALL remain audible for instrument monitoring at
its normal sample offset during pre-roll, while live-MIDI recording remains
excluded until the start position. Playback SHALL then begin at the start
position in sync, with the first event at the start tick landing at its normal
sample offset.

#### Scenario: Two-bar count-in delays the first pattern event by exactly two bars
- **GIVEN** metronome on, `:countin 2`, 120 BPM, a pattern note at tick 0
- **WHEN** the user presses play from stopped
- **THEN** no pattern voice sounds during the first 2 bars (96000 samples at 48 kHz)
- **AND** beat step-crossing events fire at samples 0, 12000, …, 84000 during pre-roll
- **AND** the tick-0 note sounds at sample 96000, in sync with the transport start position

#### Scenario: Count-in zero or metronome off starts immediately
- **GIVEN** `:countin 0`, or metronome off with any count-in value set
- **WHEN** the user presses play
- **THEN** playback starts immediately at the start position with no pre-roll, unchanged from pre-count-in behaviour

#### Scenario: Count-in from a non-zero start position
- **GIVEN** the playhead is stopped at tick T > 0 and count-in is 1 bar
- **WHEN** the user presses play
- **THEN** one pre-roll bar elapses and playback begins at tick T, with events before T suppressed and the event at T in sync

### Requirement: Count-in cancellation is clean

The system SHALL cancel a running count-in on stop, pause, seek, metronome
disable, or count-in change to 0. Pause and metronome-disable SHALL jump the
clock to the start position so playback continues/resumes immediately with
no remaining pre-roll. Stop and seek SHALL discard pre-roll state entirely.
Changing count-in to a different positive value mid-pre-roll SHALL restart
the pre-roll at the new length from the same start position. No cancellation
path SHALL leave stuck pre-roll state or a delayed phantom start on the next
play.

#### Scenario: Pause during count-in
- **GIVEN** a 2-bar count-in is running
- **WHEN** the user pauses and resumes
- **THEN** playback runs immediately from the start position with no pre-roll

#### Scenario: Metronome off during count-in
- **GIVEN** a count-in is running
- **WHEN** the user runs `:metronome off`
- **THEN** the remaining pre-roll is skipped and the pattern/song starts at the start position immediately

#### Scenario: Stop during count-in then play again
- **GIVEN** a count-in is running
- **WHEN** the user stops, then presses play
- **THEN** exactly one fresh pre-roll (if still configured and metronome on) precedes playback — no accumulated or phantom delay

### Requirement: Recording excludes the count-in pre-roll

The system SHALL NOT capture audio-record input or live-MIDI recording notes
into a take during the count-in pre-roll period. Capture SHALL begin when
playback begins at the start position. Record-arm state SHALL be unaffected
by count-in.

#### Scenario: Audio recording with count-in
- **GIVEN** an armed recording input and `:countin 1` with metronome on
- **WHEN** the user starts transport
- **THEN** no frames are captured during the pre-roll bar
- **AND** capture begins at the transport start position

#### Scenario: Live MIDI played during count-in is not recorded
- **GIVEN** MIDI recording is active and a count-in is running
- **WHEN** the user plays a live note during pre-roll
- **THEN** the note is not written into the recorded take at a wrapped or negative tick
