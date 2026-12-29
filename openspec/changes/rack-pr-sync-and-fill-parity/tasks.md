# Tasks

## 1. Playback: steps sound alongside Piano Roll notes + song telemetry

- [x] 1.1 Remove the PR-shadows-steps exclusion in Pattern-mode step evaluation (`AudioEngine`) and in Song plan compilation (`Playlist::compilePlaylistPlan`); keep `channelUsesPianoRoll` informational. Verify with engine/model unit tests: channel with steps + PR note at coincident tick fires both; steps-only and notes-only channels unchanged.
- [x] 1.2 Add absolute `songTick` to `EngineTelemetry` (published from clock total, reset on stop-rewind) and use `songTick % songLength` for the Playlist pane playhead. Verify with telemetry unit test (song tick exceeds pattern length while playing) and UI smoke render test.

## 2. Piano Roll step-notes: render + edit precedence

- [x] 2.1 PianoRollPane derives muted minimum-length pitch-60 step-notes from `stepMask` (tick `step*240`) and renders them distinctly from authored notes. Verify with UI smoke test (step-only channel shows step-notes; authored notes unchanged).
- [x] 2.2 Single-note gestures (router Enter + pane mouse) apply PR-note-first precedence: authored note at cursor → existing note toggle; step-note only → `ToggleStep`/`SetStep`. Visual operators remain notes-only. Verify with router unit tests (coincident note vs step-note, visual delete ignoring step-notes) and UI parity smoke test.

## 3. Fill parity: FL-exact menu and palette

- [x] 3.1 Channel Rack right-click menu lists only Fill each 2/4/8 steps (replace); remove 1/6/add/clear menu items. Palette entries become every-2/4/8 + Clear (drop every-1). `:fill` grammar, `F`/`<count>F`/`gF`, Visual fill, and `simulateFillSteps` unchanged. Verify with UI smoke test (menu dispatch via `simulateFillSteps`, palette entry payloads) and existing fill model tests still passing.

## 4. New Ex-commands: :clearpr, :pitch, :auto pan

- [x] 4.1 Add `ClearPianoRollChannel` + `:clearpr [<ch>]` parser form; handler clears clip (notes+slides), rebuilds schedule, undoable. Verify parser + model tests (steps untouched, undo restores).
- [x] 4.2 Add `SetChannelPitch` + `:pitch [<ch>] <semitones>` (range-validated, focused default, undoable, persisted). Verify parser + model tests and sampler trigger pitch behavior.
- [x] 4.3 Extend `:auto` parser with `:auto pan …` branch (`MixerPan` target kind; bare `:auto` unchanged). Verify parser tests and Song-mode pan evaluation test.

## 5. Pattern management: clone / delete (tombstone) / rename

- [x] 5.1 Add `tombstone` flag to `PatternData` + optional serialization (legacy files load as live). Verify serializer round-trip tests (tombstone preserved; legacy file without flag loads).
- [x] 5.2 Add `ClonePattern`/`DeletePattern`/`RenamePattern` commands + `:patclone`/`:patdel`/`:patrename` parser forms with settled guards (last-pattern refusal, active-delete fallback, tombstone revival on select, playlist clip cleanup + Song-compile defensive skip). Verify model tests for each guard and undo behavior.

## 6. Docs (both sets)

- [x] 6.1 Update `docs/wiki/` (Modes-and-Keybindings, Ex-Commands-Reference, Piano-Roll, Playlist-and-Stretch/Home as applicable) AND task-based docs (`docs/index.md`, `docs/keywords.md`, `docs/workflows/make-a-beat.md`, `docs/workflows/navigate-and-customize.md`, `docs/workflows/arrange-a-song.md` as applicable): rack↔PR sync + both-sound caveat (double-trigger), FL-exact fill menu, `:clearpr`, `:pitch`, `:auto pan`, pattern clone/delete/rename, deferred-items list. Verify all doc links resolve.

## 7. Verification matrix

- [x] 7.1 Run `default`, `radsan`, `asan-ubsan`, and `tsan` presets (`cmake --build` + `ctest`); document the known pre-existing ASan libX11 leak (test #51) separately if it recurs. All other tests must pass; OpenSpec `validate --strict` for this change passes.
