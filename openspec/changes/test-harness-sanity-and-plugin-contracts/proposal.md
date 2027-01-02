## Why

Audio, timing, and plugin-lifecycle regressions (inaudible live MIDI onset, count-in/downbeat drift, `activePlan == nullptr` silence or skipped state updates, boundary clicks/pops, DC offset, clipping, and out-of-order offline bounce calls) are currently checked ad hoc or not at all across unit and integration tests. Adding reusable sanity helpers and strict opt-in plugin contract assertions to the headless test harness makes these usability invariants cheap to enforce in CI.

## What Changes

- Add reusable audio sanity analysis helpers to `tests/TestHelpers.h` (finite check, peak `<= 1.0`, RMS, non-silent check, DC offset, max sample-to-sample jump / boundary click/pop detection).
- Add onset latency helper (first audible sample index above threshold) and `<= 1` audio block onset assertion to `tests/TestHelpers.h`.
- Add reusable downbeat / count-in recording alignment verification helper to `tests/HeadlessSessionRunner.h` (or `tests/TestHelpers.h`).
- Add opt-in strict plugin lifecycle contract assertions to `src/engine/TestPluginNode.h` (or a dedicated contract-checking wrapper/mode):
  - `prepare()` called before `processBlock()`
  - `setOfflineBounceMode(true)` (host `setNonRealtime(true)`) called before `loadStateBytes()` during offline bounce
  - Monotonic, in-bounds event sample offsets (`0 <= offset < numSamples`)
- Add a new CI test suite `tests/test_usability_invariants.cpp` (registered in `CMakeLists.txt`) covering:
  - Live MIDI onset within `<= 1` audio block
  - Downbeat / count-in recording alignment
  - `activePlan == nullptr` idle rendering (finite, non-crash, RT-safe, smoothers/state)
  - Offline bounce strict plugin call ordering
- Update `.agents/references/golden-patterns.md` to reference the new helpers and `tests/test_usability_invariants.cpp`.

## Capabilities

### New Capabilities

- `test-harness-invariants`: Reusable audio sanity, onset latency, downbeat/count-in alignment, and strict plugin lifecycle contract assertions for headless CI verification.

### Modified Capabilities

None.

## Impact

- `tests/TestHelpers.h` / `tests/TestHelpers.cpp`
- `tests/HeadlessSessionRunner.h` / `tests/HeadlessSessionRunner.cpp`
- `src/engine/TestPluginNode.h` / `src/engine/TestPluginNode.cpp`
- `tests/test_usability_invariants.cpp` (new)
- `CMakeLists.txt` (register `tests/test_usability_invariants.cpp` in `leeos_tests`)
- `.agents/references/golden-patterns.md`
- No user-facing behavior, keybinding, Ex-command, or workflow changes (docs targets `docs/wiki/`, `docs/index.md`, `docs/keywords.md`, `docs/workflows/`, `README.md` are N/A).
