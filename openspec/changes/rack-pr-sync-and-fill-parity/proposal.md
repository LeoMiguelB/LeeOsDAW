# Proposal

## Why

A feature-parity audit against FL Studio found the biggest clean-transition blocker in the core workflow: Channel Rack steps and Piano Roll notes are two disconnected stores. Steps entered in the rack never appear in the Piano Roll, and adding any Piano Roll note silently silences all steps on that channel (and vice versa edits are invisible until notes are deleted). FL keeps step sequences and piano-roll scores as one unified pattern event list — steps show in the Piano Roll as minimum-length notes, and both views edit the same data. The same audit found that the recently added step-fill presets diverge from FL (menu offers 1/2/3/4/6/8 plus add/clear entries instead of FL's Fill each 2/4/8), that the Piano Roll has no clear-all-notes function, and several small parity gaps (no channel pitch control, gain-only automation commands, grow-only pattern bank, playlist playhead wrapping per pattern instead of per song).

## What Changes

- **Channel Rack ↔ Piano Roll sync (FL parity, dual storage retained):** Piano Roll renders step hits as minimum-length muted notes at pitch 60 (ticks `step*240`); step-notes are editable by single toggle with PR-note-first precedence when a real note coincides; Visual-mode Piano Roll operators remain notes-only. Playback: steps and Piano Roll notes both sound on the same channel (PR-shadows-steps exclusion removed in Pattern mode and Song compile). Channel Rack mini-preview behavior unchanged.
- **Step fill FL parity:** right-click Channel Rack menu becomes FL-exact (Fill each 2/4/8 steps); `/` palette entries become every-2/4/8 + Clear. Replace remains the default fill mode everywhere; `add`/`toggle` modes survive only in `:fill`. Vim surfaces (`F`, `<count>F`, `gF`, Visual range fill) are kept deliberately — parity governs what fill does, not how it is invoked.
- **Piano Roll clear-all:** new `:clearpr [<ch>]` Ex-command empties a channel's Piano Roll notes (including slides), steps untouched, undoable.
- **Bundled parity fixes:** `:pitch [<ch>] <semitones>` channel pitch control (sampler trigger-time transpose, slides follow live); `:auto pan …` pan automation lanes (bare `:auto` remains gain); pattern management `:patclone [<idx> [name]]`, `:patdel <idx>` (tombstone slots, indices stable, refuses deleting the last pattern, clips referencing a deleted pattern are removed), `:patrename [<idx>] <name>`; absolute song-tick telemetry so the Playlist playhead tracks song position.
- **Deferred (documented, not in this change):** sidechain delivery into real CLAP/VST3/LV2 plugins, sample-accurate plugin-parameter automation, playlist clip drag/move editing, swing/metronome/loop-region, per-step velocity/pan/pitch graph editor.

## Capabilities

### New Capabilities
<!-- None: all behavior lands in existing capabilities -->

### Modified Capabilities
- `channel-rack`: steps and Piano Roll notes sound together (no shadowing); `:pitch` sampler transpose command; fill preset surface aligned to FL (menu/palette 2/4/8, replace default).
- `piano-roll`: step hits rendered as editable minimum-length pitch-60 notes with PR-note-first precedence; notes-only Visual operators; `:clearpr` whole-channel note clearing.
- `playlist-arrangement`: song playhead follows absolute song position; `:auto pan` lanes; pattern clone/delete (tombstones)/rename with stable indices.
- `vim-workspace`: FL-exact right-click fill menu and palette entries; keyboard fill surfaces retained.
- `audio-engine`: step evaluation no longer suppressed by Piano Roll content; absolute song-tick telemetry published for playlist display.

## Impact

- **Engine:** remove step/PR exclusion in Pattern-mode step loop and Song plan compilation; add absolute song-tick telemetry atomic.
- **Model:** new commands `ClearPianoRollChannel`, `SetChannelPitch`, `ClonePattern`, `DeletePattern`, `RenamePattern`; `PatternData` gains a tombstone flag (serialized with backward-compatible default); parser gains `:clearpr`, `:pitch`, `:auto pan`, `:patclone`, `:patdel`, `:patrename`; fill menu/palette preset lists narrowed with no command-format changes (`:fill` grammar unchanged).
- **UI:** PianoRollPane renders step-notes and routes single toggles with PR-first precedence (mouse + keyboard share the router path); ChannelRackPane right-click menu reduced to 2/4/8; WorkspaceComponent palette entries updated; PlaylistPane playhead uses absolute song tick.
- **Compatibility:** `.leeos` v2 gains an optional per-pattern tombstone flag (old files load as non-tombstone); stepMask/PianoRoll storage and undo snapshots unchanged in shape.
- **Docs:** both `docs/wiki/` and task-based docs (`docs/index.md`, `docs/keywords.md`, `docs/workflows/`) updated per project rule.
