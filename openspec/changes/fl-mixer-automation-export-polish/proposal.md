# Proposal

## Why

After completing Pass 1 (`fl-vim-daily-driver-fixes`) and Pass 2 (`fl-rack-pattern-browser-flow`), LeeOsDAW's Channel Rack, Pattern bank, Browser, and basic mouse ergonomics match FL Studio + Vim daily-driver expectations, but five high-leverage gaps remain in arrangement, mixing, recording/export, and Piano Roll polish:

1. **Audio clips in the Playlist are opaque to inspect and edit**: clips do not surface their `#id`, mixer insert routing, gain, or stretch state, `:stretch` requires knowing a clip's numeric ID, and clip routing/gain have no Ex-commands or context menu.
2. **Automation clips are flat colored bars**: users cannot see piecewise-linear envelope curves, cannot drag/add/delete breakpoints with the mouse, and cannot create an automation clip directly from a mixer fader or pan control.
3. **Mixer strips lack FL-style direct manipulation and routing visibility**: pan bars are display-only, faders and pans lack double-click / `Alt+click` reset, strips do not show armed-record or send/sidechain badges, sends cannot be removed via `:rmsend`, and narrowing the window crowds 17 strips against the 8-slot FX inspector.
4. **Recording and project/export file workflows still require typing paths**: `TransportBar` hides the `REC` indicator until recording is already active, and `:w`, `:e`, and `:export` cannot open native OS Save/Open dialogs.
5. **Piano Roll & CommandBar daily ergonomics**: composing layered melodies lacks FL-style ghost notes and a bottom velocity stalk lane, and the Vim `:` CommandBar has no `Up`/`Down` command history.

## What Changes

- **Playlist Audio Clip Readout, Cursor-Targeted `:stretch`, `:cliproute`, & `:clipgain`**:
  - Display `#<id>`, routing badge (`M` or `I1..I16`), non-zero gain dB, and stretch status (`ST` / ratio / semitones) in the `PlaylistPane` header for the clip under the cursor, plus compact `#<id> [M|I5]` on Audio clip labels.
  - Allow `:stretch <on|off> [ratio] [semitones] [origBpm]` (omitting `<clipId>`) to target the Audio clip under the Playlist cursor while keeping `:stretch <clipId> ...` backward-compatible.
  - Add undoable `cmd::SetClipRoute` (`:cliproute [clipId] <master|ins1..ins16>`) and `cmd::SetClipGain` (`:clipgain [clipId] <-60..+12>`), plus an Audio clip right-click context menu (Route, Gain, Stretch, Mute, Delete) while preserving `<`/`>` for clip resizing.
- **Playlist Automation Curves, Breakpoint Editing, & Mixer "Create Automation Clip"**:
  - Render piecewise-linear envelope curves and circular breakpoint nodes inside Automation clips in `PlaylistPane` using a pure C++20 coordinate helper in `Playlist.h/.cpp`.
  - Support interactive breakpoint editing: left-drag nodes (time clamped to clip duration, value clamped `0.0..1.0`, coalesced into a single undo transaction via `BeginUndoTransaction`/`CommitUndoTransaction`), right-click empty clip area to insert a breakpoint, and right-click an interior breakpoint to delete it, backed by undoable `cmd::SetAutomationPoints`.
  - Add **"Create Automation Clip (Gain)"** and **"Create Automation Clip (Pan)"** to the `MixerPane` fader/pan right-click menu, placing a flat 4-bar automation clip initialized to the strip's current normalized value on the first open Playlist track and opening the Playlist pane if hidden.
- **Mixer Pan Drag, Reset, Badges, `:rmsend`, & Horizontal Scroll**:
  - Make `MixerPane` pan bars horizontally draggable (`-1.0..+1.0`, coalesced undo transaction).
  - Add double-click and `Alt+click` reset to `0.0 dB` on faders and `0.0` (center) on pan bars (undoable).
  - Render per-strip red `REC` arm dots, compact route/send/sidechain badges (`->I5`, `S:2`, `SC`), and a strip right-click context menu (Arm/Disarm, Create Automation Clip, Remove Send).
  - Add undoable `cmd::RemoveMixerSend` (`:rmsend <insU> <insV|master>`) to remove send/sidechain/route edges and recompile `MixerDag` cleanly (restoring a default Master route when removing a non-Master route leaves an insert with no audio outputs, and guarding against removing an insert's sole Master route).
  - Add horizontal strip scrolling (`firstVisibleStrip_`, mouse wheel, auto-follow `cursor_.mixerStrip`) when `MixerPane` is narrowed alongside the 8-slot FX inspector.
- **Persistent Transport `REC` Toggle & Native OS Save/Open Dialogs**:
  - Render a persistent clickable `REC` toggle button (and armed-insert badge such as `ARM:I1`) in `TransportBar` that dispatches `cmd::ToggleRecording` with an auto-generated timestamped WAV path when starting without an explicit path.
  - Extend `IFileDialogBackend` with non-blocking `saveProjectFile`, `openProjectFile`, and `saveExportWavFile` methods (mockable in headless UI smoke tests).
  - Wire `:w!` (or `:w` with no current project path), `:e` (no path) / `:e!`, and `:export` (no path) / `:export!` to launch the corresponding native OS Save/Open dialog while keeping path-bearing `:w <path>`, `:e <path>`, and `:export <path> [32f|16b]` unchanged.
- **Piano Roll Ghost Notes, Velocity Stalk Lane, & CommandBar History**:
  - Render faint, non-editable ghost notes from other channels in the active pattern behind the active channel's notes, enabled by default and toggleable via `gG` in Normal mode or `:ghost [on|off|toggle]`.
  - Render a bottom velocity stalk lane (`~44 px`) horizontally aligned with the Piano Roll viewport where clicking or dragging a stalk updates that note's velocity via undoable `cmd::SetNoteVelocity` (coalesced single undo transaction).
  - Add `Up`/`Down` command history (64-entry cap, consecutive duplicate suppression, draft preservation) in `ModalInputRouter` when `InputMode::CommandBar` is active.

## Capabilities

### New Capabilities

<!-- None: all changes extend existing cohesive capabilities. -->

### Modified Capabilities

- `playlist-arrangement`: Add Audio clip `#id`/routing/gain/stretch readout and clip-level routing/gain/cursor-targeted stretch commands (`:cliproute`, `:clipgain`, `:stretch`), Automation clip curve rendering and interactive breakpoint editing (`cmd::SetAutomationPoints`), and Mixer-initiated "Create Automation Clip" workflow.
- `mixer-dag`: Add undoable send/edge removal (`:rmsend` / `cmd::RemoveMixerSend`), interactive pan drag, double-click/`Alt+click` fader and pan resets, strip arm/route/send/sidechain badges and context menu, and horizontal strip scrolling.
- `live-recording-and-export`: Add persistent `TransportBar` `REC` toggle button with armed-insert badge and timestamped default take path, plus non-blocking OS Save dialog for `:export` / `:export!`.
- `project-persistence`: Add non-blocking OS Save/Open dialogs for `:w` (when no path is set), `:w!`, `:e` (no path), and `:e!` via `IFileDialogBackend`.
- `piano-roll`: Add toggleable Ghost Notes from other channels (`gG` / `:ghost`) and an interactive bottom Velocity Stalk Lane (`cmd::SetNoteVelocity`).
- `vim-workspace`: Add CommandBar `Up`/`Down` command history with draft preservation and register the new/extended Ex-commands (`:stretch`, `:cliproute`, `:clipgain`, `:rmsend`, `:ghost`, `:w!`, `:e`, `:e!`, `:export`, `:export!`).

## Impact

- **Model (`src/model/`)**: `ProjectCommand.h`, `CommandParser.cpp`, `ModalInputRouter.h/.cpp`, `ProjectState.h/.cpp`, `Playlist.h/.cpp`, `PianoRoll.h/.cpp`.
- **UI (`src/ui/`)**: `PlaylistPane.h/.cpp`, `MixerPane.h/.cpp`, `PianoRollPane.h/.cpp`, `TransportBar.h/.cpp`, `IFileDialogBackend.h/.cpp`, `WorkspaceComponent.h/.cpp`.
- **Tests (`tests/`)**: Unit tests for command parsing, cursor-targeted clip commands, automation curve geometry/editing, `:rmsend` DAG recompilation, Piano Roll velocity & ghost-note helpers, CommandBar history, and offscreen headless UI smoke tests in `tests/test_ui_smoke.cpp` (with mocked `IFileDialogBackend` and zero real X11 windows).
- **Documentation**: Both `docs/wiki/` and task-based docs (`docs/index.md`, `docs/keywords.md`, `docs/workflows/`) plus `README.md` links updated to cover the new commands, keybindings, and mouse workflows.
- **Audio RT-Safety**: Zero new heap allocations or locks on the audio thread; all clip/automation/mixer mutations compile replacement plans off-thread and swap atomically.
