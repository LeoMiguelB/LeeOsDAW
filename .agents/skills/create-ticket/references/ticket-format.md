# Ticket / GitHub Issue Format

Every GitHub issue uses the structured format below. The goal: anyone can
understand the problem, expected behaviour, scope, and what "done" means from
the issue alone — without hunting through OpenSpec artifacts. Design detail
(decisions, alternatives, task breakdown) still lives in the OpenSpec change.

## Template

```markdown
# <Imperative title naming the user-visible symptom or outcome>

**Type:** `fix` / `feat` / `perf` / `refactor` / `ui` / `chore`
**Area:** `<brief scope>`
**Status:** `ready for implementation` / `in-progress` / `under-review` / `blocked`

## Problem

<What the user sees today. For bugs: exact repro steps. For features: the
workflow gap that motivates the work. Link evidence — commits, files, logs.>

## Expected behaviour

<What should happen instead.>

## Scope

- <In scope, one bullet per item>
- ...

## Out of scope

- <Explicit non-goals, so nobody gold-plates or duplicates a sibling ticket>

## Acceptance criteria

- [ ] <Testable condition, e.g. "engine test renders blocks with metronome
      on and asserts non-zero samples at beat offsets, silence when off">
- [ ] <Docs updated (if user-facing):>
  - [ ] `docs/wiki/` updated
  - [ ] `docs/index.md` updated
  - [ ] `docs/keywords.md` updated
  - [ ] `docs/workflows/` updated
  - [ ] `README.md` links updated

## Implementation notes

<Optional. Include for very small, clear-cut fixes where a full OpenSpec
change would be disproportionate: concrete extension points, files, and
approach. Omit otherwise — that detail belongs in the OpenSpec change.>

## Evidence

- `<path>:<line>` — <what it shows>
- Related: #<issue>, commit <sha>
```

Use repo-relative `path:line` references. Never put user-specific absolute
paths (home dir, username, hostname, local log locations) in the body —
attach logs to the issue instead.

## Rules

- **Problem and Expected are mandatory.** A one-line summary alone is not a
  ticket — that is how problems ended up documented nowhere (see the
  metronome issue: state toggled, audio never wired, empty OpenSpec stub).
- **Acceptance criteria are checklists, not prose.** Each item must be
  verifiable by a test, a manual repro, or a doc diff.
- **Scope / Out of scope** prevent silent scope creep and duplicate tickets.
  Split follow-ups into their own tickets and link them.
- **Evidence** = `file:line` references, repro steps, commits, or logs that
  prove the problem is real. No evidence, no ticket.
- **No PII in ticket bodies.** Never include personal information such as
  user home-directory paths (`/home/<user>/...`, `~`), usernames, hostnames,
  device names, or absolute local log paths in the issue text. Reference
  repo-relative paths only. When that local context matters (logs, config
  dumps), attach the log file or paste the relevant excerpt as a comment or
  attachment instead of embedding user paths in the description.
- **Optional automated PII scan:** for drafts or log excerpts, consider a
  local redaction tool such as Microsoft Presidio. Add or configure recognizers
  for user-specific paths and identifiers, and manually review its output;
  automated detection may miss PII and does not replace this rule.
- **Implementation notes (optional):** encouraged for very small fixes;
  otherwise keep design in the OpenSpec change and link it here.
- **Labels:** use real GitHub labels — `bug` for `fix`, `enhancement` for
  `feat`, `documentation` for docs chores. The Type values (`fix`, `feat`, …)
  are classification inside the body, not GitHub labels (none exist).

## Type Quick Reference

| Type       | Meaning                                            |
|------------|----------------------------------------------------|
| `fix`      | Bug fix                                            |
| `feat`     | New feature                                        |
| `perf`     | Performance improvement                            |
| `refactor` | Code restructuring, no user-visible change         |
| `ui`       | User interface change                              |
| `chore`    | Maintenance, cleanup, infrastructure, ticket hygiene |

GitHub label mapping: `fix` → `bug`, `feat` → `enhancement`, `chore` (docs) → `documentation`.

## Area Quick Reference

Brief scope categories (keep it short, e.g. `plugins`, `transport`, `mixer`, `piano-roll`, `ui`, `audio-engine`):

- `plugins` — Plugin editor behavior, hosting, detach/attach
- `transport` — Playback/recording controls, metronome, BPM, time signature
- `mixer` — Mixer strip, solo/mute, routing
- `piano-roll` — Piano roll editor, notes, automation
- `ui` — General user interface, window management
- `audio-engine` — DSP, processing, routing
- `playlist` — Playlist editing, drag-drop, stretch
- `hosting` — Plugin sandboxing, out-of-process hosting

## Status Quick Reference

| Status                    | Meaning                                       |
|---------------------------|-----------------------------------------------|
| `ready for implementation` | Ticket is defined, ready for development     |
| `in-progress`             | Work has started                              |
| `under-review`            | PR submitted, awaiting review                 |
| `blocked`                 | Waiting on external factor (design decision, dependency, etc.) |
| `done`                    | Implemented and verified                      |

## Ticket intake (agent workflow)

When an agent picks up a ticket, always start with the OpenSpec process:
**explore → propose → implement (apply)**, then link the change back into the
issue. This is the reference workflow, not an exhaustive script — add or skip
steps only with a stated reason. Model selection: highest-capability /
highest-thinking model for planning, brainstorming, exploration, design, and
grilling; cheapest / lowest-thinking model for clear-cut implementation that
follows a settled spec. (Mirrored in `.agents/README.md` and
`openspec/config.yaml` `context`.)

## Creating a New Ticket

```bash
gh issue create \
  --title "<Imperative title>" \
  --body-file <file-in-template-format> \
  --label bug   # fix → bug; feat → enhancement; docs chore → documentation
```

Example (combined with the grilling phase, which settles Problem / Expected /
Scope / Acceptance before filing):

```bash
create ticket:
  type: fix
  area: plugins
  summary: Keyboard input doesn't register after closing plugin editor and toggling play mode
  # → expanded into Problem (repro), Expected, Scope, Acceptance criteria,
  #   Evidence (file:line), with implementation notes only if the fix is tiny
  openspec-change: keyboard-focus-after-plugin-close  # if already created
```
