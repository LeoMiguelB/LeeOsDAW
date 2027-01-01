# Fix Chopper Sample Playing Only at Tail End of WAV Export (#38)

## Evidence

Measurements from an exported 48 kHz stereo float32 WAV (`ses-3-mix-1.wav`, 460,804 frames / 9.6001 s) of a 100 BPM, 64-step pattern (`ses-3.leeos`) with `Chopper.vst3` on channel 0 (17 notes spanning ticks 0-14400) and `Drummer` on channel 1:

- `0.00 s - 6.25 s`: sparse repeating peaks (Drummer only, troughs around -33 dB).
- `6.50 s - 9.60 s`: energy fills in between drum hits (-15 dB to -26 dB), confirming Chopper only becomes audible ~6.5 s (~312,000 frames) into the export.

6.5 s (~312,000 frames at 48 kHz) is far larger than typical plugin PDC latency, so trimming leading latency frames (PR #39 `f5fd998`) is not the root cause by itself.

## Confirmed Root Cause

1. `JucePluginNode` did not override `setOfflineBounceMode(bool offline)` to call `instance_->setNonRealtime(offline)`. JUCE plugins use `isNonRealtime()` to decide whether to load samples synchronously instead of asynchronously on a background thread.
2. `ProjectState::exportToWav()` called `setOfflineBounceMode(true)` **after** `offlineState.restoreSnapshot(snap)` had already instantiated plugins, called `prepare()`, and called `loadStateBytes()` (`setStateInformation()`).

Because the offline bounce renders much faster than real time, Chopper's background sample load did not finish until ~6.5 s of audio time had already been rendered silently.
