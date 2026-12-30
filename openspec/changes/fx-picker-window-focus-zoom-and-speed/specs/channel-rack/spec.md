## ADDED Requirements

### Requirement: Overriding an AudioClip channel row propagates the new sample to linked Playlist audio clips
The system SHALL propagate asynchronous sample reloads on any `ChannelKind::AudioClip` (`[AUDIO]`) channel row to all linked `PlaylistClip` instances on the Playlist timeline and rebuild the audio engine's compiled playlist plan so subsequent Song playback renders the newly loaded sample.

#### Scenario: Loading a new one-shot sample onto an `[AUDIO]` channel updates linked Playlist clips
- **GIVEN** a Channel Rack row of kind `ChannelKind::AudioClip` linked to one or more `PlaylistClipKind::Audio` clips with `samplePath == oldPath`
- **WHEN** the user loads a new sample file `newPath` onto that channel row and asynchronous sample loading completes
- **THEN** the channel's `linkedAudioSamplePath` is updated to `newPath` and its `name` is updated to the new file stem
- **AND** every linked `PlaylistClip` has its `samplePath`, `sample` pointer, and `label` updated to the new sample, its `sourceOffsetSamples` reset to `0`, and its 64-bin `waveformPeaks` recomputed from the new sample
- **AND** each linked clip's `durationTicks` is updated to the new sample's natural duration when the clip has not been manually resized or time-stretched
- **AND** the rebuilt playlist plan is pushed to the audio engine so Song playback immediately plays the new sample
