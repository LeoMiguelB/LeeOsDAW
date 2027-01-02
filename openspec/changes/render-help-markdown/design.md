# Design

## Context

The existing CMake build embeds sorted `src/ui/help_pages/*.md` files into `leeos_engine`. `HelpModel` currently extracts the first heading as the page title and stores the remaining source lines; `HelpOverlay` draws those lines in a fixed-height monospaced loop. Its scroll offset and viewport are therefore measured in source lines, not wrapped display rows. See `proposal.md` for motivation and `specs/vim-workspace/spec.md` for the behavior contract.

## Goals / Non-Goals

**Goals:**
- Keep the embedded Markdown files as the only help-content source.
- Keep Markdown parsing and navigation state independent of JUCE component lifetime and audio/MIDI devices.
- Derive wrapping and visual-row metrics from the same layout used to paint, then use those metrics for scroll clamping and motions.

**Non-Goals:**
- Add Markdown link navigation, image rendering, or general GFM support beyond constructs present in help pages.
- Change help entry points, commands, keybindings, or page text.

## Decisions

### Parse to a small help-document model with md4c

Use md4c's event callbacks to build typed blocks for headings, paragraphs, nested list items, and tables, with inline text runs carrying bold/emphasis state. Preserve heading levels and the existing page-title/header behavior. Enable md4c table parsing for the pipe tables in the current shortcut page. Keep page parsing in the headless model layer; report parser failures through the model's parse result rather than silently falling back to displaying Markdown source.

**Alternative considered:** Keep parsing Markdown markers in `HelpOverlay`. Rejected because it couples syntax interpretation to painting and makes parser behavior difficult to unit-test without a GUI.

### Keep geometry-dependent wrapping in the overlay; keep scroll state in the model

The overlay will convert the parsed document into visual-row descriptors using available modal width and JUCE font metrics. Descriptors retain block/style, indentation, table cell, and source-text ranges needed for painting and test assertions. The overlay supplies total and visible visual-row counts to `HelpModel`; existing motion handling continues to own the offset and clamps against those layout-derived counts. Recompute descriptors on page, width, or size changes and clamp the offset whenever row counts change.

**Alternative considered:** Pre-wrap parsed text to fixed character counts in `HelpModel`. Rejected because glyph widths and available modal width are presentation-dependent; fixed counts would either clip or waste space across fonts and sizes.

### Preserve embedded content and build integration

Keep the current sorted CMake embedding flow and add md4c as a pinned FetchContent dependency linked to the target that compiles the parser. Parsing occurs when embedded pages are loaded, not on the audio thread. No help parsing or layout work is added to real-time callbacks.

**Alternative considered:** Load Markdown files at runtime. Rejected because it would break the existing single-source embedded-content behavior and make installed builds depend on source-tree files.

### Verify semantic parsing separately from rendered layout

Extend `tests/test_help_model.cpp` with fixture-driven checks for heading depth, paragraphs, nested list structure, bold key-name runs, table rows/cells, embedded-page parity, and visual-row scroll clamping. Extend the existing offscreen help smoke coverage in `tests/test_ui_smoke.cpp` to render actual embedded pages and a narrow modal, inspect row descriptors for styles and wrapping, and scroll to the final visual row to prove wrapped content remains reachable. Keep the tests hardware/display-independent; do not require audio or a native window.

## Risks / Trade-offs

- [md4c's table extension or CMake target differs from assumptions] → Pin a known md4c release and confirm its public header, table flag, and target during implementation before wiring it into the engine.
- [Font metrics or resize changes alter row counts while the user is scrolled] → Rebuild layout from the current dimensions and clamp the existing model offset against the new total and visible row counts.
- [Table columns become too narrow in small modals] → Allocate stable column widths from available space, wrap cell text, and keep table rows in the normal visual-row sequence rather than clipping them.
- [Parser callback state mishandles nested blocks or inline spans] → Keep callback state local to each parse and cover nested lists, bold runs, and multi-row tables with independent model tests.

## Migration Plan

No persisted data or help-page content migration is needed. The existing Markdown files remain embedded at build time; rebuilding with the new parser changes only their in-overlay presentation. Rollback consists of reverting the dependency, model, and overlay changes together.
