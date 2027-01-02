## Context

GitHub issue #57 requests reusable audio/timing sanity helpers and strict plugin contract assertions in the test harness, plus a new CI test suite `tests/test_usability_invariants.cpp`.

### Golden Patterns Cited

- **§3 Real-Time Audio Engine, DSP & Lock-Free Messaging** (`.agents/references/golden-patterns.md`): `src/engine/AudioEngine.h` / `AudioEngine.cpp` — zero heap allocations / zero locks on the audio thread; audit every early-return path including `activePlan == nullptr`.
- **§4 Plugin Hosting, Sandboxing & Offline Export** (`.agents/references/golden-patterns.md`): `src/engine/PluginNode.h`, `src/engine/TestPluginNode.h`, `src/engine/OfflineExporter.h` — keep plugin host calls behind `IPluginNode` seams; verify offline bounce ordering relative to state restoration.
- **§7 Headless System, Soak & Golden Regression Tests** (`.agents/references/golden-patterns.md`): `tests/HeadlessSessionRunner.h`, `tests/TestHelpers.h`, `tests/test_system_soak.cpp`, `tests/test_golden_regression.cpp`.

## Goals / Non-Goals

**Goals:**
- Provide small, deterministic, header-friendly audio analysis and assertion helpers in `leeos::test` (`tests/TestHelpers.h`).
- Provide reusable onset-latency (`<= 1` audio block) and downbeat/count-in alignment assertions.
- Provide opt-in strict lifecycle contract tracking on `TestPluginNode` so existing tests remain unaffected unless they opt in.
- Cover live MIDI onset, downbeat/count-in alignment, `activePlan == nullptr` idle rendering, and offline bounce plugin ordering in `tests/test_usability_invariants.cpp`.

**Non-Goals:**
- Changing production audio engine, plugin host, or offline exporter behavior unless a newly added invariant test exposes a real bug (which would be fixed separately or after approval).
- Adding user-facing features or documentation changes outside `.agents/references/golden-patterns.md`.
- Running builds or tests locally (CI runs `leeos_tests`).

## Decisions

### 1. Audio Sanity Helpers (`tests/TestHelpers.h`)

Define a pure struct `AudioSanityReport` in `namespace leeos::test`:

```cpp
struct AudioSanityReport
{
    bool finite = true;
    float peak = 0.0f;
    float rms = 0.0f;
    float dcOffset = 0.0f;
    float maxJump = 0.0f; // max |sample[i] - sample[i - 1]|
};
```

Provide:
- `AudioSanityReport analyzeBuffer(const float* data, int numSamples) noexcept`
- `void assertAudioSanity(const float* left, const float* right, int numSamples, float maxPeak = 1.0f, float minRms = 0.0f, float maxDcOffset = 0.05f, float maxJump = 1.5f)`

### 2. Onset Latency Helper (`tests/TestHelpers.h`)

Provide:
- `int findFirstAudibleSample(const float* data, int numSamples, float threshold = 1e-4f) noexcept` (returns `-1` if no sample exceeds `threshold`)
- `void assertOnsetWithinBlocks(const float* left, const float* right, int numSamples, int blockSize, int maxBlocks = 1, float threshold = 1e-4f)`

### 3. Downbeat / Count-In Alignment Helper (`tests/HeadlessSessionRunner.h` / `.cpp`)

Provide a reusable helper function (or method on `HeadlessSessionRunner`) that configures a count-in recording run, renders frames across the count-in boundary, injects/records an event on the downbeat, and asserts the recorded onset aligns with the expected tick/sample position within tolerance.

### 4. Strict Plugin Lifecycle Contract Assertions (`src/engine/TestPluginNode.h` / `.cpp`)

`IPluginNode` exposes `setOfflineBounceMode(bool offline) noexcept` (`src/engine/PluginNode.h:168`). Add opt-in strict contract tracking to `TestPluginNode`:
- `void setStrictContractMode(bool enabled) noexcept` (default `false` so existing tests are untouched)
- Override `setOfflineBounceMode(bool offline) noexcept override` to record offline mode state and call ordering.
- Track:
  - `prepared_` (`prepare()` called before `processBlock()`)
  - `offlineBounceMode_` / `offlineModeSetBeforeLoad_` (`setOfflineBounceMode(true)` before `loadStateBytes()` when offline bounce is active)
  - Event slice validation: `0 <= ev.sampleOffset < numSamples` and monotonic `ev.sampleOffset >= prevOffset`
- Expose atomic/const violation counters (`contractViolations()` / `lastContractViolation()`) with zero heap allocations and zero locks inside `processBlock()`.

### 5. CI Test Suite (`tests/test_usability_invariants.cpp`)

Add `tests/test_usability_invariants.cpp` to `leeos_tests` in `CMakeLists.txt` covering:
1. Live MIDI onset latency `<= 1` audio block + audio sanity check.
2. Downbeat / count-in recording alignment using the reusable helper.
3. `activePlan == nullptr` idle rendering (finite, silent or expected idle output, zero RT allocations via `RtAllocGuard`).
4. Offline bounce strict plugin contract ordering (`prepare()` before `processBlock()`, `setOfflineBounceMode(true)` before `loadStateBytes()`, monotonic in-bounds event offsets).

## Risks / Trade-offs

- **Default `maxJump` / `maxDcOffset` thresholds:** Overly tight defaults could cause false positives on intentional step/transient test signals; make thresholds explicit parameters with conservative defaults.
- **RT-safety in `TestPluginNode`:** Strict contract checks inside `processBlock()` must only use atomics/POD fields (no strings, no allocations, no locks).
- **Pre-existing ordering or idle-path bugs:** If `tests/test_usability_invariants.cpp` fails in CI, Part 3 of `preflight-audit` will be used to trace the exact production root cause.
