# Delta Spec: PLAY Mode 2D Pointer Expression

## ADDED Requirements

### Requirement: Pure 2D Expression Mapping
The system SHALL provide a hardware-independent 2D expression mapping model with normalized coordinates `(x, y)` in `[-1, +1]` centered at `(0, 0)`.

#### Scenario: Pure vertical sweep
- **WHEN** the pointer moves purely vertically near `x = 0` (within the cardinal deadzone)
- **THEN** `volumeGain` SHALL vary from an audible floor (muting only at extreme bottom `y <= -0.98`) through unity gain at `y = 0` to boost at `y = +1`
- **AND** `axisC` SHALL remain `0.0`.

#### Scenario: Pure horizontal sweep
- **WHEN** the pointer moves purely horizontally near `y = 0` (within the cardinal deadzone)
- **THEN** `volumeGain` SHALL remain at unity gain (`1.0`)
- **AND** `axisB` SHALL vary smoothly across `[-1, +1]`
- **AND** `axisC` SHALL remain `0.0`.

#### Scenario: Diagonal bloom
- **WHEN** both `|x|` and `|y|` exceed the cardinal deadzone
- **THEN** `axisC` SHALL bloom smoothly into `(0, 1]`.

### Requirement: Modal Capture Lifecycle in PLAY Mode
The system SHALL allow toggling Expression Capture only inside `PLAY` mode. Pressing `Esc` or exiting `PLAY` mode SHALL always release capture immediately and restore normal OS cursor control.

#### Scenario: Release mode Spring vs Latch
- **WHEN** release mode is `SPRING` and capture is disengaged
- **THEN** `(x, y)` SHALL reset to `(0, 0)`.
- **WHEN** release mode is `LATCH` and capture is disengaged
- **THEN** `(x, y)` SHALL retain its last position.

### Requirement: Real-Time Safe Smoothed Audio Routing
The audio engine SHALL apply expression outputs on the audio thread using lock-free, allocation-free one-pole smoothing with no audible zipper noise.

### Requirement: Visual HUD and Statusline Feedback
When Expression Capture is active in `PLAY` mode, the UI SHALL display a compact HUD overlay with `(X, Y)` crosshair, neutral center, zone feedback, release mode (`SPRING`/`LATCH`), and live readouts for `Volume`, `Axis B`, and `Diagonal C`.
