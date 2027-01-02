# Proposal

## Why

The sample picker displays the UTF-8 middle-dot separator as `Â·`, making fixed UI instructions visibly incorrect. Issue #27 confirmed related JUCE ASCII-conversion paths, unsafe HelpOverlay conversions, and byte-wise UTF-8 filename rendering that also misaligns fuzzy highlights.

## What Changes

- Use explicit UTF-8-safe JUCE conversions for confirmed SamplePicker, Paths Manager, empty Channel Rack, playlist target-label, and HelpOverlay text paths.
- Render sample-picker filename rows by Unicode code point and map fuzzy byte-match positions to their containing rendered code points.
- Add focused headless regressions for the confirmed punctuation, dynamic labels, HelpOverlay conversion, UTF-8 filenames, and highlight placement while preserving ASCII output.
- Keep Windows filesystem narrow-string encoding separate; issue #27 identified it as an unverified portability risk, not a confirmed rendering defect.

## Capabilities

### New Capabilities
- `ui-text-rendering`: User-visible UI text preserves intended Unicode characters when rendered.

### Modified Capabilities

## Impact

- `SamplePickerOverlay`, `PathsManagerOverlay`, `ChannelRackPane`, `WorkspaceComponent`, and `HelpOverlay`.
- Sample-picker UTF-8 filename segmentation and fuzzy-highlight byte offsets.
- Automated UI/text regression coverage for confirmed paths.
- Documentation only if the confirmed fix changes documented user-facing behavior or workflows.
