# Spec Delta

## Purpose

Defines reliable rendering of user-visible UI text so valid Unicode input is displayed as intended across the affected text paths.

## ADDED Requirements

### Requirement: Preserve Unicode in affected UI text paths
The system SHALL display intended Unicode characters for valid UTF-8 text in the confirmed SamplePicker, Paths Manager, empty Channel Rack, playlist target-label, and HelpOverlay paths.

#### Scenario: Rendering the sample-picker footer separator
- **WHEN** the sample-picker footer displays its middle-dot separator
- **THEN** the separator is rendered as `·` and not as mojibake such as `Â·`

#### Scenario: Rendering affected Unicode text
- **WHEN** a confirmed affected UI path displays valid UTF-8 text containing non-ASCII characters, including punctuation or help text
- **THEN** the displayed text preserves those intended characters

#### Scenario: Rendering UTF-8 sample filenames and fuzzy matches
- **WHEN** the sample picker displays a UTF-8 filename such as `café.wav` with fuzzy match positions after a multibyte character
- **THEN** each Unicode code point renders once and the match highlight appears under the character identified by the match position

### Requirement: Preserve existing ASCII UI text
The system SHALL continue to display existing ASCII UI text unchanged while correcting affected Unicode rendering.

#### Scenario: Rendering existing ASCII text
- **WHEN** an affected UI text path displays text containing only ASCII characters
- **THEN** the displayed characters and text content remain unchanged
