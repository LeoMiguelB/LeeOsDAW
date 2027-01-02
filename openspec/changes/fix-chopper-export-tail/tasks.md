# Tasks

- [x] Record measured RMS envelope evidence and confirmed root cause in OpenSpec artifacts.
- [x] Override `JucePluginNode::setOfflineBounceMode` to propagate `setNonRealtime(offline)`.
- [x] Set `offlineBounceMode_` on offline `ProjectState` before `restoreSnapshot` and invoke `setOfflineBounceMode(true)` before `prepare` and `loadStateBytes`.
- [x] Add headless regression test verifying `setOfflineBounceMode(true)` precedes `loadStateBytes()` and asserting note onset placement in the exported WAV.
- [ ] Verify in CI (no local build/test per repo policy).
