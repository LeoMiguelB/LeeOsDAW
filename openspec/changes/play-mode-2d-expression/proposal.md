# Proposal: Add 2D Pointer Expression Controller to PLAY Mode

**GitHub Issue:** #46
**Status:** proposed
**Related:** #45 (standalone POC validation of pointer capture, deadzone, and 3-way feel)

## Why

LeeOsDAW's `PLAY` mode currently provides 2-row QWERTY note playback with static stepped velocity (`src/model/QwertyPiano.h:127-135`) and no continuous live expression controller driven from the computer itself. Because `PLAY` mode is an explicit modal performance state where keyboard controls stay primary and `Esc` always guarantees an immediate exit, capturing relative pointer movement for live 2D expression is safe inside `PLAY` mode without disrupting any other mode.

## What Changes

- **Pure 2D expression mapping model (`src/model/ExpressionController.h`):**
  - Hardware-independent, deterministic, lock-free mapping from relative pointer deltas `(dx, dy)` into a bounded normalized 2D space `(x, y)` in `[-1, +1]`.
  - 3-way axis semantics with cardinal deadzone:
    - **Vertical axis (`Y`):** Volume / Expression. Neutral `Y = 0` is unity gain (`0 dB`); moving up boosts; moving down attenuates toward an audible floor (muting only at extreme bottom) so pure horizontal sweeps along `Y = 0` remain audible.
    - **Horizontal axis (`X`):** Axis B (selectable target: pan, pitch/vibrato, plugin parameter, or mixer send), audible while `Y` stays near center.
    - **Diagonal zone (`|X| > deadzone && |Y| > deadzone`):** Axis C (emergent third parameter) that stays at zero on pure cardinal motion and blooms smoothly only in diagonal zones.
  - Release modes: `SPRING` (returns to `(0, 0)` on release/disengage) and `LATCH` (holds last position).
  - Status badge formatting and zone classification (`Neutral`, `Vertical`, `Horizontal`, `Diagonal`).
- **Modal input & Ex-commands (`src/model/ProjectCommand.h`, `src/model/ModalInputRouter.{h,cpp}`, `src/model/CommandParser.cpp`):**
  - Toggle Expression Capture inside `PLAY` mode without affecting any other mode (`NORMAL`, `INSERT`, `VISUAL`, `COMMAND`, `PALETTE`, `PICKER`, `HELP`).
  - Pressing `Esc` or exiting `PLAY` mode always releases pointer capture immediately and restores normal OS cursor control (alongside existing All Notes Off behavior).
  - Ex-command `:expr` / `:expression` support for toggling capture, release mode (`spring`/`latch`), sensitivity, deadzone, and axis targets (`b`/`c`).
- **Real-time audio engine routing (`src/engine/AudioTypes.h`, `src/engine/AudioEngine.{h,cpp}`, `src/engine/SamplerVoicePool.h`):**
  - Lock-free, allocation-free smoothed application of Volume, Axis B, and Axis C using existing `OnePoleSmoother` to prevent zipper noise.
  - `AudioCommandType::SetExpressionState` carries the normalized 3-way values (and target routing) trivially-copyably into the audio thread.
- **UI HUD & statusline (`src/ui/ExpressionHudOverlay.{h,cpp}`, `src/ui/StatuslineBar.{h,cpp}`, `src/ui/WorkspaceComponent.{h,cpp}`):**
  - Compact on-screen HUD when Expression Capture is active in `PLAY` mode showing `(X, Y)` crosshair, neutral center, cardinal vs. diagonal zone feedback, capture state, release mode (`SPRING` / `LATCH`), and live readouts for `Volume`, `Axis B`, and `Diagonal C`.
  - Statusline badge integration when Expression Capture is active.
  - Relative pointer delta ingestion in `WorkspaceComponent` when `PLAY` capture is active, releasing immediately on `Esc`, mode exit, or focus loss.
- **Documentation:**
  - Update BOTH `docs/wiki/` and task-based docs (`docs/index.md`, `docs/keywords.md`, `docs/workflows/`), plus `README.md` if affected, including the accepted OS palm-rejection limitation ("Disable touchpad while typing").
- **Tests:**
  - Unit tests for pure mapping, deadzone, 3-way derivation, `SPRING`/`LATCH` state transitions, and modal `PLAY` capture lifecycle (`tests/test_expression_controller.cpp`).
  - Headless audio integration test feeding scripted `(dx, dy)` trajectories through `AudioEngine::processBlock` and verifying smooth, deterministic gain/pan modulation with no NaN/Inf or discontinuities.

## Out of Scope

- Raw `/dev/input` (`evdev`), root/privileged HID capture, or OS-specific multi-touch/pressure APIs.
- Bypassing OS palm rejection / "Disable touchpad while typing".
- Recording continuous expression trajectories into Playlist Automation Clips or `.leeos` project persistence.
- Adding new built-in sampler filter/distortion DSP beyond existing channel, plugin, and mixer targets.
