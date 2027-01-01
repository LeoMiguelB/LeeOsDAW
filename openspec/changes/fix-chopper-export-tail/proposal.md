## Why
Issue #38: exporting a project with a latency-reporting plugin instrument (Chopper) yields audio only at the tail. Live playback is correct.

## Root cause
`ProjectState::exportToWav` rendered `totalFrames + pdcTail` and wrote all frames, so the plugin's latency delayed content by the latency and the leading latency region was never discarded. Plugin-reported latency (learned at runtime by the out-of-process node) was also absent from the compiled plan's PDC, so `pdcTail` could be 0.

## What changes
- `ExportOptions.headTrimFrames`: `OfflineExporter::bounceEngine` discards leading latency frames.
- `exportToWav` uses max(plan PDC, plugin `ownLatencySamples()`) as tail and head trim.
- Regression test in `tests/test_recording_and_export.cpp`.
