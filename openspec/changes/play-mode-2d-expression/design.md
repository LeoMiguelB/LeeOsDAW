# Design: 2D Pointer Expression Controller for PLAY Mode

## Architecture

```mermaid
flowchart LR
    UI["WorkspaceComponent\n(OS mouse deltas in PLAY mode)"] -->|dx, dy| Model["ExpressionController\n(pure, header-only)"]
    Router["ModalInputRouter\n(PLAY mode, Esc release)"] --> Model
    Model -->|ExpressionOutput\nvol, axisB, axisC| CmdQ["SpscQueue<AudioCommand>"]
    CmdQ --> Engine["AudioEngine::processBlock\n(OnePoleSmoother, RT-safe)"]
    Engine --> Voices["SamplerVoicePool /\nChannel gain & pan"]
    Model --> HUD["ExpressionHudOverlay &\nStatuslineBar"]
```

## Pure Mapping Model (`src/model/ExpressionController.h`)

- **Shared convention with #45 POC:** Single pure, header-only C++20 model in `leeos` namespace with zero JUCE or OS dependencies.
- **Coordinate space:** `(x, y)` in `[-1.0f, +1.0f]`, centered at `(0, 0)`.
- **Relative delta accumulation:** `applyDelta(float dx, float dy)` scales by `sensitivity`, adds to `(x, y)`, and clamps each axis to `[-1, +1]`. Note: screen `dy > 0` (down) maps to negative `y` so moving the pointer up boosts volume.
- **Cardinal deadzone:** `deadzone` (default `0.15f`, clamped `[0.02f, 0.45f]`).
  - `absX = |x|`, `absY = |y|`.
  - **Zone classification:**
    - `absX <= dz && absY <= dz` → `Neutral`
    - `absX > dz && absY > dz` → `Diagonal`
    - `absY >= absX` → `Vertical`
    - otherwise → `Horizontal`
- **3-way output derivation:**
  - **Volume (`volumeGain`):** Derived from `y`.
    - At `y == 0`: unity gain `1.0f` (`0 dB`).
    - For `y > 0`: smooth boost up to `+6 dB` (`~2.0f`).
    - For `y < 0`: attenuates smoothly toward an audible floor (`-24 dB`, `~0.063f`), muting (`0.0f`) only at the extreme bottom (`y <= -0.98f`).
  - **Axis B (`axisB`):** Signed `x` rescaled smoothly outside `deadzone` (`[-1, +1]`), remaining `0.0f` inside the horizontal deadzone.
  - **Diagonal C (`axisC`):** Smooth emergent product in `[0, 1]`:
    - `dxNorm = clamp((absX - dz) / (1 - dz), 0, 1)`
    - `dyNorm = clamp((absY - dz) / (1 - dz), 0, 1)`
    - `axisC = dxNorm * dyNorm`
    - Guaranteed `0.0f` on pure vertical (`|x| <= dz`) and pure horizontal (`|y| <= dz`) motion.
- **Release mode:**
  - `ExpressionReleaseMode::Spring`: disengaging/releasing resets `(x, y)` to `(0, 0)`.
  - `ExpressionReleaseMode::Latch`: disengaging/releasing preserves the last `(x, y)`.

## Audio-Thread Safety & Smoothing

- `AudioCommandType::SetExpressionState` added to `src/engine/AudioTypes.h`:
  - `floatValue1`: `volumeGain` (linear)
  - `floatValue2`: `axisB` (`[-1, +1]`)
  - `doubleValue`: `axisC` (`[0, 1]`)
  - `boolValue1`: `active`
- `AudioEngine` owns three `OnePoleSmoother` instances (default `12 ms` time constant) for `volumeGain`, `axisB`, and `axisC`.
- No heap allocation, no locks, no OS calls on the audio thread.

## Unit-Test Seams & Headless System-Test Harness

- **Unit seam:** `ExpressionController` is pure header-only math/state with no JUCE or OS singletons. Tests feed scripted `(dx, dy)` trajectories and assert exact coordinates, zone classification, deadzone suppression, 3-way outputs, and `Spring`/`Latch` transitions.
- **Modal seam:** `ModalInputRouter` handles `PLAY` mode expression toggle and guaranteed `Esc` release deterministically via `KeyInput`.
- **Headless audio seam:** `AudioEngine::processBlock` accepts `AudioCommandType::SetExpressionState` over the existing lock-free `SpscQueue<AudioCommand>`, allowing deterministic offline rendering and smoothness verification.

## Verification Strategy

- Unit tests in `tests/test_expression_controller.cpp`:
  - Coordinate clamping and delta sensitivity
  - Pure vertical sweep keeps `axisC == 0` and neutral `Y = 0` at unity gain
  - Pure horizontal sweep along `Y = 0` keeps `volumeGain == 1.0f` and `axisC == 0`
  - Diagonal sweep blooms `axisC` smoothly in `(0, 1]`
  - `Spring` resets on release; `Latch` holds position
  - `ModalInputRouter` `PLAY` mode toggle, `Esc` guaranteed release, and isolation from other modes
- Headless audio integration test in `tests/test_expression_controller.cpp`:
  - Scripted `(dx, dy)` trajectory through `AudioEngine::processBlock`
  - Verifies smoothed gain transition (no zipper step), finite output, and clean return to neutral
- Note: Per repo rules, tests are written here and executed in CI (not locally).
