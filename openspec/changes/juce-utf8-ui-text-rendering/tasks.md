# Tasks

## 1. Confirm evidence-backed scope

- [x] 1.1 Review issue #27 evidence and limit implementation to confirmed JUCE ASCII-conversion sites, unsafe HelpOverlay conversions, and byte-wise filename rendering with byte-based match spans; verify scope against the recorded reproductions and conversion paths.

## 2. Add deterministic regression coverage

- [x] 2.1 Add headless Catch2 tests for UTF-8-safe JUCE conversion of the middle dot, em dash, playlist target label, HelpOverlay text, and ASCII; verify tests exercise the shared conversion helper and reject mojibake output.
- [x] 2.2 Add Catch2 tests for rendering-unit segmentation and byte-span-to-codepoint highlight mapping using `café.wav`, including a match after `é`; verify byte-based matcher output maps to intended visible characters.

## 3. Correct confirmed UI rendering

- [x] 3.1 Replace confirmed narrow-string ASCII conversions with explicit UTF-8-safe construction in SamplePicker footer/preview and target chip, Paths Manager title/footer, empty Channel Rack copy, and HelpOverlay page indicator/title/body; verify those call sites use the tested helper and ASCII labels remain unchanged.
- [x] 3.2 Render SamplePicker filenames by Unicode code point and apply fuzzy highlights by byte-span overlap; verify `café.wav` displays once per code point and match marks remain aligned after multibyte characters.

## 4. Document and verify behavior

- [x] 4.1 Document corrected Unicode display expectation in relevant pages in both `docs/wiki/` and task-based docs (`docs/index.md`, `docs/keywords.md`, `docs/workflows/`), and ensure README links remain valid; verify both doc sets describe the same behavior without implying Windows path support.
