# Spec Delta: live-recording-and-export

## ADDED Requirements

### Requirement: Persistent configurable default Recordings and Export directories
The system SHALL persist optional custom `recordingsDir` and `exportDir` settings in `paths.json` and use them whenever recording or exporting without an explicit directory path, falling back cleanly to project-relative or temporary defaults when unset.

#### Scenario: Recording an armed take into a custom configured Recordings directory
- **WHEN** the user configures a custom Recordings directory in `paths.json` (or via `:paths` tab 3), arms a mixer insert, and triggers `:rec` (or clicks the Transport Bar `REC` button) with no explicit output path
- **THEN** the system creates the configured Recordings directory if needed and writes the timestamped take WAV file inside it without allocating or blocking on the audio thread

#### Scenario: Exporting audio using a custom configured Export directory
- **WHEN** the user configures a custom Export directory in `paths.json` (or via `:paths` tab 3) and triggers `:export` (OS Save dialog) or `:export mix.wav` (bare filename with no directory separator)
- **THEN** the OS Save WAV dialog opens rooted at the configured Export directory, and a bare filename resolves inside the configured Export directory while explicit absolute or relative paths with directory components remain unchanged
