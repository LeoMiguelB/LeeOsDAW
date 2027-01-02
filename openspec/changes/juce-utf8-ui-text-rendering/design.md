# Design

## Context

See proposal.md - Why. Issue #27 confirmed narrow UI conversions that interpret UTF-8 literals or `std::string::c_str()` as ASCII, plus a separate byte-wise filename renderer whose fuzzy positions remain byte offsets. Existing picker tests cover model behavior; focused rendering-data helpers can be tested headlessly without raster or display-server assumptions.

## Goals / Non-Goals

**Goals:**
- Keep the implementation scope limited to paths backed by issue #27 findings.
- Ensure confirmed text passed to JUCE preserves UTF-8 characters and ASCII content.
- Render UTF-8 filenames as code points while retaining byte-based fuzzy-matcher contracts and correctly projecting byte spans onto rendered characters.
- Add deterministic regression coverage without requiring audio, MIDI, or a display server.

**Non-Goals:**
- Audit other UI text paths independently of issue #27.
- Change copy, file/path semantics, localization, or unrelated UI behavior.
- Resolve Windows filesystem narrow-string encoding; the audit marked it as a separate, unverified portability risk.

## Decisions

- **Convert at each confirmed JUCE boundary.** Use a shared explicit UTF-8 conversion helper for the SamplePicker footer/preview and target chip, Paths Manager title/footer, empty Channel Rack copy, and HelpOverlay page indicator/title/body. This avoids changing unrelated, already-safe `std::string` conversions.
- **Keep fuzzy matching byte-based.** `FuzzyMatcher` returns byte offsets. Split displayed valid UTF-8 into code points with their source byte spans and highlight a rendered code point when a match byte falls inside its span; do not alter query/matcher semantics.
- **Test conversion and mapping directly.** Add Catch2 tests for `·`, em dash, ASCII, playlist labels, help text, `café.wav` code-point segmentation, and highlight positions after `é`. Exercise the same shared helpers used by the UI and avoid font-dependent pixel goldens.
- **Keep verification hardware-independent.** Unit tests for conversion and filename spans plus existing headless UI test compilation are relevant. Audio soak, concurrency, and real-time sanitizers do not exercise changed behavior and are not applicable.
- **Document the rendering expectation.** Update matching UI documentation in both doc sets and keep README links consistent without changing workflow instructions.

## Risks / Trade-offs

- [A direct conversion remains in a confirmed path] → Search each audit-listed call site and use the shared helper consistently.
- [A byte match falls within a multibyte character] → Map each byte position to its containing code point and test matches on both sides of `é`.
- [Font-dependent tests are flaky across machines] → Assert Unicode code points in the text supplied to JUCE, not raster pixels.

## Migration Plan

No persisted data or migration is involved. Rollback consists of reverting the UI text conversion changes and their tests.
