# Spec Delta

## ADDED Requirements

### Requirement: In-DAW help renders supported Markdown structure
The system SHALL render embedded help-page headings, paragraphs, nested lists, bold spans, and tables as readable native documentation without exposing Markdown formatting markers.

#### Scenario: Rendering help-page structure
- **WHEN** a user opens a help page containing headings, paragraphs, nested lists, bold key names, or a shortcut table
- **THEN** the overlay displays each supported construct with distinguishable hierarchy, emphasis, indentation, and table structure while retaining the page title in the existing header

### Requirement: Help content wraps and scrolls by visual rows
The system SHALL wrap help text within the modal content width and make every rendered row reachable through existing scroll motions.

#### Scenario: Scrolling through wrapped help content
- **WHEN** a paragraph or list item wraps across multiple rows and the user scrolls with `j`/`k`, counted motions, page motions, or the mouse wheel
- **THEN** scrolling advances through rendered rows without skipping or clipping wrapped text, and clamps at the first and last content rows
