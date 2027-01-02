## ADDED Requirements

### Requirement: Audio sanity analysis helpers
The test harness SHALL provide reusable audio buffer analysis and Catch2 assertion helpers in `leeos::test` that verify:
- All samples are finite (`std::isfinite`)
- Peak absolute amplitude is `<= maxPeak` (default `1.0f`)
- RMS amplitude is computable and optionally checked against a minimum threshold (non-silent)
- DC offset (mean sample value) is within tolerance
- Maximum sample-to-sample jump (`|x[i] - x[i-1]|`) is within tolerance to detect boundary clicks/pops

#### Scenario: Clean sine buffer passes sanity checks
- **WHEN** `analyzeBuffer` and `assertAudioSanity` run on a finite, normalized, zero-mean sine buffer
- **THEN** `finite` is `true`, `peak <= 1.0f`, `rms > 0.0f`, DC offset is near zero, and `maxJump` is within bounds

#### Scenario: Clipped, NaN, or clicking buffer fails sanity checks
- **WHEN** `analyzeBuffer` runs on a buffer containing NaN/Inf, peak `> 1.0f`, excessive DC offset, or a sudden full-scale discontinuity
- **THEN** the corresponding report field reflects the violation

### Requirement: Onset latency helper and assertion
The test harness SHALL provide a helper returning the first audible sample index whose absolute amplitude exceeds a configurable threshold (or `-1` if none), and an assertion verifying onset occurs within `<= 1` audio block.

#### Scenario: Live MIDI onset within one block
- **WHEN** a live MIDI note-on is sent to `HeadlessSessionRunner` and audio is rendered
- **THEN** `findFirstAudibleSample` returns a valid index and `assertOnsetWithinBlocks` passes with `maxBlocks = 1`

### Requirement: Reusable downbeat and count-in alignment verification
The test harness SHALL provide a reusable helper to verify that recording after a count-in aligns the captured downbeat event with the expected transport position.

#### Scenario: Downbeat recorded after count-in aligns
- **WHEN** the downbeat/count-in alignment helper runs against the headless session runner
- **THEN** the recorded event onset matches the expected downbeat position within the configured sample tolerance

### Requirement: Opt-in strict plugin lifecycle contract assertions
`TestPluginNode` SHALL support an opt-in strict contract mode (disabled by default) that records violations without heap allocation or locks in `processBlock()`:
- `prepare()` called before `processBlock()`
- `setOfflineBounceMode(true)` called before `loadStateBytes()` during offline bounce
- Event sample offsets are in-bounds (`0 <= sampleOffset < numSamples`) and monotonically non-decreasing

#### Scenario: Strict contract mode catches missing prepare or bad offsets
- **WHEN** strict contract mode is enabled on `TestPluginNode` and `processBlock()` is called before `prepare()` or with out-of-bounds/non-monotonic event offsets
- **THEN** the violation counter increments deterministically without crashing or allocating on the audio thread

#### Scenario: Offline bounce honors plugin call ordering
- **WHEN** offline export runs against a `TestPluginNode` with strict contract mode enabled
- **THEN** zero contract violations are recorded (`setOfflineBounceMode(true)` precedes `loadStateBytes()`, `prepare()` precedes `processBlock()`, and all event offsets are valid)

### Requirement: Usability invariants CI test suite
The project SHALL include `tests/test_usability_invariants.cpp` in `leeos_tests` (`CMakeLists.txt`) covering live MIDI onset, downbeat/count-in alignment, `activePlan == nullptr` idle rendering, and offline bounce strict plugin ordering.

#### Scenario: Test suite is wired into CMake/CTest
- **WHEN** `LEEOS_BUILD_TESTS` is `ON`
- **THEN** `tests/test_usability_invariants.cpp` is compiled into `leeos_tests` and discovered by Catch2
