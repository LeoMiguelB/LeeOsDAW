# Design: Offline Bounce Mode Before Plugin State Restore

1. Override `JucePluginNode::setOfflineBounceMode(bool offline) noexcept` to call `instance_->setNonRealtime(offline)`.
2. Add `offlineBounceMode_` flag on `ProjectState`, set to `true` on `offlineState` in `ProjectState::exportToWav()` **before** `offlineState.restoreSnapshot(snap)`.
3. In `ProjectState::restoreSnapshot()`, immediately after instantiating a plugin via `pluginFactory_`, call `p->setOfflineBounceMode(true)` when `offlineBounceMode_` is `true` — before `prepare()` and `loadStateBytes()`.
4. Add a headless regression test in `tests/test_recording_and_export.cpp` using `OfflineReadinessStubPlugin` that asserts `setOfflineBounceMode(true)` is called before `loadStateBytes()` and verifies note onset occurs within the first 512 frames of the exported WAV.
