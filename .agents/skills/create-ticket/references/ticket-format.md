# Ticket / GitHub Issue Format

## Changelog-Style Entry

Every GitHub issue for this project follows this compact format:

```markdown
# <Title>

**Type:** `<fix>` / `<feat>` / `<perf>` / `<refactor>` / `<ui>` / `<chore>`  
**Area:** `<brief scope>`  
**Summary:** `<concise description of the issue or change>`

**OpenSpec Change:** `openspec/changes/<change-name>`  
**Status:** `ready for implementation` / `in-progress` / `under-review` / `blocked`
```

## Type Quick Reference

| Type | Meaning |
|------|---------|
| `fix` | Bug fix |
| `feat` | New feature |
| `perf` | Performance improvement |
| `refactor` | Code restructuring, no user-visible change |
| `ui` | User interface change |
| `chore` | Maintenance, cleanup, infrastructure |

## Area Quick Reference

Brief scope categories (keep it short, e.g., `plugins`, `transport`, `mixer`, `piano-roll`, `ui`, `audio-engine`):

- `plugins` - Plugin editor behavior, hosting, detach/attach
- `transport` - Playback/recording controls, metronome, BPM, time signature
- `mixer` - Mixer strip, solo/mute, routing
- `piano-roll` - Piano roll editor, notes, automation
- `ui` - General user interface, window management
- `audio-engine` - DSP, processing, routing
- `playlist` - Playlist editing, drag-drop, stretch
- `hosting` - Plugin sandboxing, out-of-process hosting

## Status Quick Reference

| Status | Meaning |
|--------|---------|
| `ready for implementation` | Ticket is defined, ready for development |
| `in-progress` | Work has started |
| `under-review` | PR submitted, awaiting review |
| `blocked` | Waiting on external factor (design decision, dependency, etc.) |
| `done` | Implemented and verified |

## OpenSpec Linking

Every ticket **must** include an OpenSpec Change reference:

```
**OpenSpec Change:** openspec/changes/<change-name>
```

This links the GitHub issue to the corresponding OpenSpec change artifact, which contains:
- `proposal.md` - Why this change is needed, full rationale
- `design.md` - Design decisions, capabilities, impact analysis
- `.openspec.yaml` - Metadata (created date, schema)
- Tasks and verification plans

The GitHub issue contains only the concise summary; all implementation details, DSP considerations, UI specs, and test criteria remain in the OpenSpec change files.

## Creating a New Ticket

When creating a ticket, provide:

1. **Type** - From the quick reference above
2. **Area** - Brief scope category
3. **Summary** - Concise description (max ~100 chars, changelog-style)
4. **OpenSpec Change** - Name of existing change, or "new" if creating a new one

### Example: New Ticket Creation

```bash
create ticket:
  type: fix
  area: plugins
  summary: Detach button does nothing instead of popping plugin editor into native OS window
  openspec-change: plugin-editor-native-os-detach
```