## MODIFIED Requirements

### Requirement: Playlist Pattern clips and in-RAM Audio clips
The system SHALL allow placing, moving, trimming, slicing, muting, and deleting Pattern and in-RAM Audio clips on any Playlist track. Song-mode Audio clips SHALL loop identically across every loop iteration with clean chunk splitting across the loop wrap boundary and zero RT heap allocations. Slicing an Audio clip SHALL advance the right half's source sample offset (accounting for stretch and sample rate) and recompute each half's 64-bin waveform peaks from its exact sample window.

#### Scenario: Playing overlapping Pattern and Audio clips on the Playlist
- **WHEN** Track 1 plays a Pattern clip while Track 2 plays a trimmed in-RAM Audio clip routed to Insert 05
- **THEN** both clips render concurrently in sample-accurate sync through their respective mixer inserts with zero real-time heap allocations

#### Scenario: Looping an Audio clip across multiple Song iterations
- **WHEN** a Song-mode Playlist contains a standard or stretched Audio clip spanning up to or across the song loop length and playback runs continuously for three full loop iterations across uneven block sizes (`127`, `128`, and `512` samples)
- **THEN** Loops 1, 2, and 3 produce identical, finite, non-silent audio with zero dropped samples at loop wrap boundaries and zero real-time heap allocations

#### Scenario: Slicing an Audio clip preserves acoustic continuity and windowed waveforms
- **WHEN** the user slices an Audio clip strictly inside its duration using `S`
- **THEN** the left clip ends at the slice tick, the right clip starts at the slice tick with its `sourceOffsetSamples` advanced by the exact sliced duration (accounting for active `stretchRatio`, BPM-locked effective stretch, and sample rate), and both halves display 64-bin `waveformPeaks` computed strictly from their respective `[sourceOffsetSamples, sourceOffsetSamples + spanSamples)` windows

### Requirement: Playlist modal Vim and mouse parity
The system SHALL allow navigating, editing, slicing, trimming, time-stretching, and yanking/pasting Playlist clips via modal Vim keystrokes or mouse interactions through the same command pipeline. An FL-style Stretch Toggle (`T`, `[STRETCH]` header badge) SHALL switch `[count]>`/`[count]<` and right-edge mouse drags on Audio clips between trimming (OFF) and pitch-preserving stretching (ON, single undo transaction). Direct `[count]}`/`[count]{` and `:fit <bars>` SHALL always stretch Audio clips.

#### Scenario: Yanking and repeating a 4-bar arrangement section
- **WHEN** the user selects clips across tracks in Playlist Visual mode, yanks them, moves the cursor forward 4 bars, and executes a counted paste (`2p`)
- **THEN** all selected Pattern, Audio, and Automation clips duplicate at exact 960 PPQN offsets matching equivalent mouse duplication

#### Scenario: Toggling Playlist Stretch mode and resizing Audio clips via keyboard or mouse
- **WHEN** the user presses `T` in Playlist Normal mode to enable Stretch mode (`[STRETCH]` badge visible) and presses `>` or drags an Audio clip's right edge by 1 bar
- **THEN** the Audio clip time-stretches smoothly to the new duration while preserving pitch, mouse drag commits as a single undoable transaction, and pressing `T` again returns `>` / `<` and right-edge drag to non-destructive trimming

#### Scenario: Direct 1-key stretch and exact bar fit without toggling Stretch mode
- **WHEN** Stretch mode is OFF and the user presses `2}` or executes `:fit 4` (supporting `0.125..256.0` bars) with the Playlist cursor on an Audio clip
- **THEN** the Audio clip time-stretches directly to the requested duration (clamped to the achievable `[0.25x, 4.0x]` stretch ratio range) as a single undoable edit

## ADDED Requirements

### Requirement: Truthful Playlist cut and slice indicator
The system SHALL draw a high-contrast vertical cut line and top notch caret on the exact left edge (`cursor.playlistTick`) of the Playlist cursor box and show `Cut @ Bar B.b (S)` in the Playlist header whenever the Playlist is focused and the cursor tick lies strictly inside a sliceable clip. On empty space or a clip's `startTick` edge, the Playlist SHALL render only the normal cursor box without a cut caret or header cut badge.

#### Scenario: Cursor positioned strictly inside a Playlist clip
- **WHEN** the Playlist pane is focused and `clip.startTick < cursor.playlistTick < clip.startTick + clip.durationTicks`
- **THEN** the Playlist draws a vertical cut line and top notch caret on the cursor's exact left edge and displays `Cut @ Bar B.b (S)` in the Playlist header

#### Scenario: Cursor positioned on empty space or a clip start boundary
- **WHEN** the Playlist pane is focused and the cursor tick is on empty timeline space or equal to a clip's `startTick`
- **THEN** the Playlist renders the normal cursor box without a cut caret or `Cut @ Bar B.b (S)` header indicator
