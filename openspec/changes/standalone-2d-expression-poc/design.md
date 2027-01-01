# Design

## Architecture Overview

```mermaid
flowchart LR
    Pointer["Relative Pointer\n(dx, dy)"] --> Model["ExpressionPadModel\n(pure C++20, headless)"]
    Keys["Keys / UI Buttons\n(C, Esc, S, Space)"] --> Model
    Model --> Outputs["ExpressionOutputs\n(volume, axisB, diagonalC)"]
    Outputs --> Atomics["Lock-free Atomics"]
    Atomics --> Synth["ExpressionSynth\n(RT-safe, smoothed DSP)"]
    Synth --> Audio["juce::AudioDeviceManager\n(callback)"]
    Model --> HUD["ExpressionPadComponent\n(2D XY HUD + readouts)"]
```

## Components & Seams

### 1. `ExpressionPadModel` (Pure Logic / Unit-Test Seam)
Located in `src/expression_poc/ExpressionPadModel.h` and `ExpressionPadModel.cpp`. No JUCE headers, no I/O, no heap allocation.

- **Enums & Structs**:
  - `enum class CaptureState { Idle, Captured };`
  - `enum class ReleaseMode { Spring, Latch };`
  - `enum class PadZone { Center, Vertical, Horizontal, Diagonal };`
  - `struct ExpressionOutputs { float volume; float axisB; float diagonalC; PadZone zone; };`
- **State**:
  - `x_`, `y_` in `[-1.0f, 1.0f]`, initialized to `(0.0f, 0.0f)`.
  - `captureState_` initialized to `CaptureState::Idle`.
  - `releaseMode_` initialized to `ReleaseMode::Spring`.
  - `soundOn_` initialized to `false`.
  - `sensitivity_` (default `0.004f` per pixel).
  - `deadzone_` (default `0.15f`).
- **Methods**:
  - `setCaptureState(CaptureState)` / `toggleCapture()` / `releaseEscape()`:
    - On exit from `Captured` to `Idle` (including `releaseEscape()`), if `releaseMode_ == ReleaseMode::Spring`, reset `(x_, y_)` to `(0.0f, 0.0f)`.
    - If `releaseMode_ == ReleaseMode::Latch`, preserve `(x_, y_)`.
  - `setReleaseMode(ReleaseMode)` / `toggleReleaseMode()`.
  - `setSoundOn(bool)` / `toggleSound()`.
  - `applyPointerDelta(float dx, float dy)`:
    - Only applies when `captureState_ == CaptureState::Captured`.
    - `x_ = clamp(x_ + dx * sensitivity_, -1.0f, 1.0f)`.
    - `y_ = clamp(y_ - dy * sensitivity_, -1.0f, 1.0f)` (screen Y is down, expression Y is up).
  - `computeOutputs() const`:
    - **Volume (`Y`)**:
      - `y == 0.0f` -> `1.0f` (unity gain).
      - `y > 0.0f` -> `1.0f + 0.5f * y` (up to `1.5f` boost).
      - `y < 0.0f` -> if `y <= -0.98f` return `0.0f` (mute at extreme bottom); else smoothly attenuate from `1.0f` down to floor `0.15f` so pure horizontal sweeps along `Y = 0` stay clearly audible.
    - **Axis B (`X`, Filter Cutoff normalized `[0, 1]`)**:
      - Linearly mapped from `x` in `[-1, 1]` to `[0.0f, 1.0f]` (`0.5f * (x + 1.0f)`), with deadzone optional only for zone label so continuous sweeps feel smooth.
    - **Diagonal C (Emergent Drive `[0, 1]`)**:
      - Computes excess beyond deadzone on each axis:
        - `ex = max(0.0f, (|x| - deadzone_) / (1.0f - deadzone_))`
        - `ey = max(0.0f, (|y| - deadzone_) / (1.0f - deadzone_))`
      - `diagonalC = clamp(std::sqrt(ex * ey), 0.0f, 1.0f)` (strictly `0.0f` whenever `|x| <= deadzone_` or `|y| <= deadzone_`, smooth bloom in diagonal quadrants, `1.0f` at corners `(±1, ±1)`).
    - **Zone**:
      - Both `|x| <= deadzone_` and `|y| <= deadzone_` -> `Center`.
      - Only `|y| > deadzone_` -> `Vertical`.
      - Only `|x| > deadzone_` -> `Horizontal`.
      - Both `|x| > deadzone_` and `|y| > deadzone_` -> `Diagonal`.

### 2. `ExpressionSynth` (RT-Safe DSP / Headless Test Seam)
Header-only `src/expression_poc/ExpressionSynth.h`. Zero heap allocation, zero locks, pure C++20.
- `prepare(double sampleRate)`
- `processSample(bool soundOn, float targetVolume, float targetAxisB, float targetDiagonalC)` -> `float`
- One-pole exponential smoothers for `volume`, `axisB`, `diagonalC`, and `gate` (anti-click).
- Oscillator: fundamental sawtooth (110 Hz, A2) + subtle octave-below triangle/sine sub for body.
- Filter: simple one-pole resonant-free low-pass (or 2-pole SVF) with cutoff mapped exponentially from `axisB` (`180 Hz` to `8000 Hz`).
- Drive: soft-clip `std::tanh(sample * (1.0f + 5.0f * diagonalC))` blended by `diagonalC`.
- Output scaled by `smoothedVolume * smoothedGate * 0.25f` for safe headroom.

### 3. Standalone App (`src/expression_poc/main.cpp`)
- `juce::JUCEApplication` wrapping a single `DocumentWindow` (`ExpressionPocWindow`) and `ExpressionPocComponent`.
- Implements `juce::AudioIODeviceCallback` reading atomic targets (`std::atomic<float>`, `std::atomic<bool>`) written on the message thread.
- Keyboard shortcuts:
  - `Esc`: Immediate `model_.releaseEscape()`, restores OS cursor (`MouseCursor::NormalCursor`, `setUnboundedMouseMovement(false)`).
  - `C`: Toggle capture (`MouseCursor::NoCursor`, `setUnboundedMouseMovement(true)`).
  - `S`: Toggle `SPRING` / `LATCH`.
  - `Space`: Toggle drone sound ON/OFF.
- Displays 2D XY pad with neutral center crosshair, cardinal deadzone band shading, diagonal corner tint, live cursor dot, state pills (`IDLE`/`CAPTURED`, `SPRING`/`LATCH`, `SOUND ON`/`OFF`), numeric readouts (`Volume`, `Axis B (Cutoff)`, `Diagonal C (Drive)`), and a visible note on laptop OS palm rejection ("Disable touchpad while typing" ~200–500 ms delay; external mice unaffected).

## Verification Strategy
- **Unit tests (`tests/test_expression_poc.cpp`)**:
  - Default state: `Idle`, `Spring`, `soundOn == false`, `(0, 0)`, `volume == 1.0f`, `axisB == 0.5f`, `diagonalC == 0.0f`, `PadZone::Center`.
  - Capture guard: pointer deltas ignored while `Idle`.
  - Relative deltas & clamping: `dx`, `dy` accumulate and clamp to `[-1, +1]`, screen-Y inverted to expression-Y.
  - Axis mapping: pure `Y` leaves `diagonalC == 0.0f`, pure `X` leaves `diagonalC == 0.0f` and `volume == 1.0f`, diagonal blooms `diagonalC > 0.0f` up to `1.0f` at corners.
  - Extreme bottom `y <= -0.98f` mutes (`volume == 0.0f`), intermediate negative `y` stays above floor.
  - Spring-back vs. Latch on `releaseEscape()` and `toggleCapture()`.
  - `ExpressionSynth` headless test: finite output, zero when gate settles off, smooth ramp without NaN/Inf or sudden step jump, higher RMS/harmonic energy with `diagonalC` and `axisB`.
- No local builds or test runs performed in this session (CI executes them).
