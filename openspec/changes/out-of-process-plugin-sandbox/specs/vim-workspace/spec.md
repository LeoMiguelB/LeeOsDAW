# Spec Delta

## ADDED Requirements

### Requirement: Sandbox control and crashed-plugin reload UI bindings
The system SHALL expose `:sandbox <per-plugin|shared|off>` to configure plugin isolation mode, `:reload` and `gr` (Normal mode) to reload a crashed or active plugin slot on the focused Channel Rack channel or Mixer FX strip, and display visible `CRASHED` status indicators in the affected pane and statusline.

#### Scenario: Switching sandbox mode from the Command Bar
- **WHEN** the user enters `:sandbox shared` (or `:sandbox off` or `:sandbox per-plugin`) and presses `Enter`
- **THEN** the system updates the active sandbox policy for newly loaded plugins and displays confirmation in the statusline

#### Scenario: Surfacing and reloading a crashed plugin slot
- **WHEN** a sandboxed plugin worker crashes while loaded on a Channel Rack channel or Mixer FX slot
- **THEN** the affected row or strip displays a visible `CRASHED` badge, the statusline reports the crash, and pressing `gr` in Normal mode (or running `:reload`) respawns the worker from cached state and clears the badge
