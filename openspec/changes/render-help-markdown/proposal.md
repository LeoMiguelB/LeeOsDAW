# Proposal

## Why

The in-DAW help overlay currently displays Markdown source as monospaced lines, leaving heading hierarchy, list structure, emphasis, and shortcut tables unreadable as documentation. Rendering the existing embedded pages as native formatted content will make help usable without changing its navigation or source-of-truth workflow.

## What Changes

- Parse the Markdown constructs used by embedded help pages with md4c.
- Render heading levels, paragraphs, nested lists, bold spans, and tables with native JUCE styling, spacing, and subtle table rules.
- Wrap text to the modal width and scroll by rendered visual rows so wrapped content remains reachable with existing motions.
- Add parser/model and offscreen UI coverage for formatting, wrapping, and scroll reachability.
- Update help-view documentation in the wiki and task-based guides; maintain README links where needed.

## Capabilities

### New Capabilities

None.

### Modified Capabilities

- `vim-workspace`: Help pages render supported Markdown structures as readable native documentation, wrap to the overlay width, and remain fully reachable while scrolling by visual row.

## Impact

- `src/model/HelpModel.*`: Replace source-line display data with a testable parsed help-document model and visual-row scroll state.
- `src/ui/HelpOverlay.*`: Lay out and draw structured Markdown content, including wrapping, emphasis, list indentation, and tables.
- `CMakeLists.txt`: Add md4c and link it to the parser/model target while retaining build-time embedding of `src/ui/help_pages/*.md`.
- `tests/test_help_model.cpp` and `tests/test_ui_smoke.cpp`: Cover parsing/model semantics and offscreen formatting, wrapping, and scroll reachability.
- `docs/wiki/`, `docs/index.md`, `docs/keywords.md`, `docs/workflows/`, and README links as needed.
