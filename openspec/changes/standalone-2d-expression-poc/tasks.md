# Tasks

## 1. Pure Expression Pad Model
- [ ] 1.1 Create `src/expression_poc/ExpressionPadModel.h` and `src/expression_poc/ExpressionPadModel.cpp` implementing `CaptureState`, `ReleaseMode`, `PadZone`, `ExpressionOutputs`, bounded relative delta accumulation, cardinal deadzone, 3-way axis mapping, and spring-back/latch lifecycle.
- [ ] 1.2 Add unit tests in `tests/test_expression_poc.cpp` covering default state, capture guard, clamping, screen-Y inversion, 3-way mapping, extreme-bottom mute, and spring/latch transitions.

## 2. RT-Safe Synth Engine
- [ ] 2.1 Create header-only `src/expression_poc/ExpressionSynth.h` with allocation-free, lock-free smoothed oscillator, low-pass filter (`Axis B`), harmonic drive (`Diagonal C`), and gain (`Volume`).
- [ ] 2.2 Add headless DSP tests in `tests/test_expression_poc.cpp` verifying finite output, gate silencing, parameter smoothing, and distinct response to `Volume`, `Axis B`, and `Diagonal C`.

## 3. Standalone POC App & CMake Wiring
- [ ] 3.1 Create `src/expression_poc/main.cpp` with single-window JUCE UI, relative unbounded pointer capture, `Esc` release guarantee, `C`/`S`/`Space` shortcuts, 2D XY HUD, live numeric readouts, and visible OS palm-rejection notice.
- [ ] 3.2 Update `CMakeLists.txt` to add the separate `leeos_expression_poc` executable target (without modifying `leeos_daw`) and include `src/expression_poc/ExpressionPadModel.cpp` + `tests/test_expression_poc.cpp` in `leeos_tests`.

## 4. Handoff
- [ ] 4.1 Commit changes on the ticket branch, push, open a PR referencing #45, and update issue #45 with the OpenSpec change reference and `under-review` label.
