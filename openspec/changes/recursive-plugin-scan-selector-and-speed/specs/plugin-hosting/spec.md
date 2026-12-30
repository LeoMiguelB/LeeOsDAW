## MODIFIED Requirements

### Requirement: Crash-safe out-of-process plugin scanning and caching
The system SHALL recursively discover and validate installed CLAP, VST3, and LV2 plugins across configured directories and their nested subdirectories in a separate scanner process, pruning plugin bundle directories once recognized, guarding against symlink directory cycles, skipping hidden dot-subdirectories while permitting hidden scan roots, caching valid descriptors to disk, and quarantining plugins that crash or time out.

#### Scenario: Discovering plugins nested inside vendor and category subdirectories
- **WHEN** a plugin scan runs on a configured root directory containing `.clap`, `.vst3`, or `.lv2` plugins nested one or more subdirectories deep
- **THEN** the scanner discovers and probes every valid plugin across all nested non-hidden subdirectories and adds them to the plugin catalog

#### Scenario: Pruning plugin bundle directories without descending into internal contents
- **WHEN** recursive scanning encounters a `.vst3` or `.lv2` directory bundle containing internal `Contents/` binaries or subdirectories
- **THEN** the scanner probes the bundle directory once at its root and does not descend into its internal subdirectories

#### Scenario: Guarding against symlink cycles and unreadable subdirectories
- **WHEN** a scanned directory tree contains a symbolic link loop back to an ancestor directory or an unreadable subdirectory
- **THEN** the scanner detects already-visited canonical directories to prevent infinite recursion, skips unreadable entries without failing the scan, and completes cleanly

#### Scenario: Allowing hidden scan roots while skipping hidden subdirectories
- **WHEN** a scan is invoked on a hidden root directory (such as `~/.vst3`, `~/.clap`, or `~/.lv2`) that contains both visible plugin folders and a hidden dot-subdirectory (such as `.cache` or `.git`)
- **THEN** the scanner traverses the hidden root directory and its visible subdirectories while skipping the hidden dot-subdirectory

#### Scenario: Scanning a directory containing a crashing plugin
- **WHEN** a plugin scan encounters a malformed or crashing plugin binary
- **THEN** the scanner subprocess terminates without crashing the main DAW process, records the offending plugin in a persistent blacklist, and continues scanning all remaining plugins

#### Scenario: Loading cached plugin descriptors on subsequent startups
- **WHEN** the application starts and a valid plugin scan cache exists on disk
- **THEN** the DAW populates the plugin catalog from cache without re-probing unchanged binaries
