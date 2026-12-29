# channel-rack Delta Specification

## ADDED Requirements

### Requirement: Channel Rack vertical viewport scrolling
The system SHALL maintain a vertical scroll offset (`scrollRow`) in the Channel Rack so all 32 channels remain accessible when sharing height with docked Piano Roll and Playlist panes, auto-following `cursor_.channel`, responding to mouse-wheel scrolling, and keeping all row/step/button/drop hit-testing aligned with the scrolled viewport.

#### Scenario: Navigating and clicking Channel 12 in a compact docked Channel Rack
- **WHEN** a project has 16 channels, the Channel Rack viewport fits 6 rows at once, and the user moves the keyboard cursor to Channel 12 (or scrolls down with the mouse wheel) and clicks Step 5 on Channel 12
- **THEN** `scrollRow` adjusts so Channel 12 is visible, and clicking Step 5 toggles Channel 12's Step 5 rather than an off-by-scroll channel
