# Spec Delta: plugin-hosting

## ADDED Requirements

### Requirement: Persistent configurable plugin search paths
The system SHALL persist plugin search directory configuration to `~/.config/LeeOsDAW/paths.json` (with an injectable path for headless testing), merging built-in OS default search paths (marked `isDefault = true` and individually toggleable via `enabled`) with user-added custom directories (`isDefault = false`, `enabled = true` by default), and preserving backward-compatible migration of existing `browser_roots.json` sample roots on first load.

#### Scenario: Scanning all enabled default and custom plugin paths
- **WHEN** a user disables one default OS search path, adds a custom plugin directory, and runs `:scan` with no directory argument
- **THEN** the scanner probes every currently enabled default and custom directory, skips disabled directories, and reports total discovered and blacklisted plugin counts

#### Scenario: Auto-saving explicit scan directories
- **WHEN** a user runs `:scan /custom/clap/dir` with an explicit directory path
- **THEN** the system deduplicates and persists `/custom/clap/dir` as an enabled custom plugin path in `paths.json` and scans it immediately

#### Scenario: Persisting path toggles across restarts
- **WHEN** a user disables a default plugin search path or adds a custom plugin path and restarts the application
- **THEN** the reloaded `paths.json` preserves the exact enabled/disabled flags and custom plugin path list without duplicating built-in defaults

### Requirement: Viewing and clearing quarantined plugin blacklist entries
The system SHALL allow inspecting quarantined plugin paths and clearing the plugin blacklist (`clearBlacklist`) from the Paths Manager (`B` action) so previously crashed or updated plugins can be re-probed on subsequent scans.

#### Scenario: Clearing a blacklisted plugin and re-scanning
- **WHEN** a crashing plugin is quarantined in the blacklist and the user clears the blacklist from the Paths Manager and triggers a scan
- **THEN** the persistent blacklist file is emptied, `isBlacklisted` returns false for the plugin path, and subsequent scans probe the plugin binary again
