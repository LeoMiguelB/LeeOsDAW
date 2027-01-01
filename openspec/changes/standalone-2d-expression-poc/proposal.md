# Proposal

## Why

LeeOsDAW's `PLAY` mode supports 2-row QWERTY note playback with static stepped velocity and no continuous live expression controller driven from the computer itself. Before integrating 2D pointer expression into the main DAW engine, mixer, and recording pipeline, we need a minimal standalone proof-of-concept (POC) app to validate interaction feel, relative pointer capture, `Esc` release guarantee, and 3-way axis mapping (`Y` volume, `X` axis B, and diagonal `X+Y` emergent parameter) in isolation.

## What Changes

- **Pure 2D Expression Pad Model (`src/expression_poc/ExpressionPadModel.h/.cpp`)**: Hardware-independent, deterministic C++20 state machine and mapping math that handles:
  - Modal capture lifecycle (`Idle` vs. `Captured`) with guaranteed immediate `Esc` exit.
  - Release mode toggle (`Spring` returns to `(0, 0)` on release/disengage; `Latch` holds last position).
  - Relative pointer delta accumulation (`dx`, `dy`) into bounded normalized space `[-1, +1] x [-1, +1]` so motion does not stall at screen edges.
  - 3-way axis mapping with cardinal deadzone:
    - `Y` (vertical): Volume / Expression. Neutral center (`Y = 0`) is audible unity gain (`1.0`); up boosts (e.g., up to `1.5`); down attenuates toward an audible floor (or mutes only at extreme bottom `Y <= -0.98`).
    - `X` (horizontal): Second distinct parameter (e.g., low-pass filter cutoff / brightness normalized `[0, 1]`).
    - Diagonal (`|X| > deadzone && |Y| > deadzone`): Third emergent parameter (`Diagonal C`, e.g., harmonic drive/saturation) that remains `0.0` on pure vertical or pure horizontal motion and blooms smoothly only in diagonal zones.
  - Sound/drone latch state (`soundOn` bool).
- **Minimal Built-in Synth Engine (`src/expression_poc/ExpressionSynth.h`)**: Header-only, RT-safe, allocation-free, lock-free tone/synth voice using smoothed parameters (one-pole exponential smoothing) to prevent clicks/zipper noise:
  - Rich harmonic oscillator (saw/sub blend) so low-pass filter cutoff (`Axis B`) is unmistakably audible.
  - One-pole / state-variable low-pass filter driven by `Axis B`.
  - Soft-clip harmonic drive (`tanh` blend) driven by `Diagonal C`.
  - Output gain driven by `Volume`.
- **Standalone Single-Window POC App (`src/expression_poc/main.cpp`)**: Separate JUCE GUI executable (`leeos_expression_poc`) with:
  - Zero alterations to the main `LeeOsDAW` binary, `AudioEngine`, `WorkspaceComponent`, `SamplerVoicePool`, or `PluginNode`.
  - Sound/drone toggle button (`Space` or click), capture toggle (`C` or click pad), `Esc` immediate release guarantee, and release mode toggle (`S` or button: `SPRING` / `LATCH`).
  - Relative pointer capture using JUCE mouse events / cursor hiding + unconstrained delta tracking when captured.
  - Visual 2D XY HUD showing current `(X, Y)`, neutral center crosshair, cardinal deadzone vs. diagonal zone shading, capture state (`IDLE` / `CAPTURED`), release mode (`SPRING` / `LATCH`), sound/drone state, live numeric readouts (`Volume`, `Axis B`, `Diagonal C`), and a visible notice about the OS palm-rejection ("Disable touchpad while typing") limitation.
- **Headless Unit Tests (`tests/test_expression_poc.cpp`)**: Catch2 tests covering pure `ExpressionPadModel` state transitions, bounding, deadzone, 3-way mapping, spring-back/latch, and `ExpressionSynth` RT-safety / finite output / click-free smoothing.

## Capabilities

### New Capabilities

- `expression-pad-poc`: Standalone 2D pointer expression POC executable and pure mapping model (separate from main DAW behavior).

### Modified Capabilities

_(None — main `LeeOsDAW` behavior is unchanged.)_

## Impact

- **New files**:
  - `src/expression_poc/ExpressionPadModel.h`
  - `src/expression_poc/ExpressionPadModel.cpp`
  - `src/expression_poc/ExpressionSynth.h`
  - `src/expression_poc/main.cpp`
  - `tests/test_expression_poc.cpp`
- **Build (`CMakeLists.txt`)**: Add `leeos_expression_poc` executable target and register `tests/test_expression_poc.cpp` in `leeos_tests` (or a small test target linked into `leeos_tests`).
- **No changes** to main `LeeOsDAW` app logic, `docs/wiki/`, `docs/workflows/`, or `README.md`.
- **No new dependencies**: Uses existing JUCE (`juce_gui_basics`, `juce_audio_devices`) and Catch2.
