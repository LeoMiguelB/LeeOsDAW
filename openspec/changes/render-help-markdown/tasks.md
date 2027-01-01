# Tasks

## 1. Parse embedded help Markdown

- [x] 1.1 Add a pinned md4c FetchContent dependency and parse embedded page text into typed help blocks and inline runs, preserving heading levels, nested list structure, bold spans, and table cells; verify with focused cases in `tests/test_help_model.cpp` and retain the existing embedded-text/on-disk equality check.

## 2. Render and scroll visual rows

- [x] 2.1 Build JUCE-metric-based row descriptors for headings, paragraphs, nested lists, bold spans, and tables; render hierarchy, wrapping, table spacing/rules, and style without source markers, and verify descriptors plus valid offscreen rendering in `tests/test_ui_smoke.cpp`.
- [x] 2.2 Drive `HelpModel` scroll bounds from total and visible rendered rows, recompute/clamp after page or modal-size changes, and verify `j`/`k`, counted motions, page motions, and wheel scrolling can reach the last wrapped row in offscreen UI coverage.

## 3. Document formatted help

- [x] 3.1 Update the help-view details in `docs/wiki/` and task-based docs (`docs/index.md`, `docs/keywords.md`, and `docs/workflows/`), maintain README links if affected, and verify all referenced help-view documentation is mutually consistent.
