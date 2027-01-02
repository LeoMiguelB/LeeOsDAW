## 1. Test Harness Sanity & Timing Helpers

- [x] 1.1 Add `AudioSanityReport`, `analyzeBuffer`, and `assertAudioSanity` (finite, peak `<= 1.0`, RMS, non-silent, DC offset, max sample-to-sample jump) to `tests/TestHelpers.h`
- [x] 1.2 Add `findFirstAudibleSample` and `assertOnsetWithinBlocks` (`<= 1` audio block) to `tests/TestHelpers.h`
- [x] 1.3 Add reusable downbeat / count-in recording alignment verification helper to `tests/HeadlessSessionRunner.h` / `tests/HeadlessSessionRunner.cpp`

## 2. Strict Plugin Lifecycle Contract Assertions

- [x] 2.1 Add opt-in strict contract mode (`setStrictContractMode`, violation counters, zero RT alloc/lock) to `src/engine/TestPluginNode.h` / `src/engine/TestPluginNode.cpp`
- [x] 2.2 Override `setOfflineBounceMode(bool)` in `TestPluginNode` to verify `setOfflineBounceMode(true)` before `loadStateBytes()` during offline bounce
- [x] 2.3 Verify `prepare()` before `processBlock()` and monotonic in-bounds event offsets (`0 <= offset < numSamples`) in `TestPluginNode::processBlock()`

## 3. CI Test Suite & Golden Patterns

- [x] 3.1 Add `tests/test_usability_invariants.cpp` covering live MIDI onset, downbeat/count-in alignment, `activePlan == nullptr` idle rendering, and offline bounce strict plugin ordering
- [x] 3.2 Register `tests/test_usability_invariants.cpp` in `CMakeLists.txt` (`leeos_tests`)
- [x] 3.3 Update `.agents/references/golden-patterns.md` §7 to list the new sanity helpers and `tests/test_usability_invariants.cpp`
