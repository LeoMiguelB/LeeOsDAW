# LeeOsDAW — Agent Rules

Canonical detail lives in `.agents/README.md` (skills & constraints),
`openspec/config.yaml` (OpenSpec context/rules), and
`.agents/skills/create-ticket/references/ticket-format.md` (ticket format).
This file is the short root summary most harnesses load first; when it
conflicts with those, they win.

## Model selection

- Planning, brainstorming, exploration, design, grilling: use the
  highest-capability, highest-thinking model available.
- Clear-cut implementation following an already-settled spec: use the
  cheapest, lowest-thinking model that can do it reliably.
- When only low-thinking models are available, still run the
  `preflight-audit` skill's Pre-Implementation Gate and stop for user
  approval before editing source code. Use `.agents/references/golden-patterns.md`
  to mirror canonical subsystem patterns.

## Ticket intake

When picking up a ticket, always start with the OpenSpec process:
**explore → propose → [user gate] → implement (apply)**, then reference the
change from the issue. Always stop for user approval before coding on `spike`,
`poc`, `feat`, `ui`, or any ticket with material open questions or explicit
approval gates (e.g. wireframes). Decide low-level implementation, test, and CI
details yourself in `design.md` using existing conventions and
`.agents/references/golden-patterns.md` — do not ask the user about internal
naming, interface reuse, test trigger mechanics, default thresholds, or CI step
flags. Before opening or merging any PR, run the `preflight-audit` Pre-PR /
Pre-Merge Audit.

New tickets follow the structured format in
`.agents/skills/create-ticket/references/ticket-format.md`
(Problem / Expected / Scope / Out of scope / Acceptance criteria / Evidence;
implementation notes only for very small fixes). Labels: `fix`→`bug`,
`feat`→`enhancement`, docs `chore`→`documentation`.

No PII in ticket bodies: never include user home-directory paths, usernames,
hostnames, device names, or absolute local log paths. Use repo-relative
paths; attach logs (or excerpt them in a comment) when local context matters.

## Branching & PRs

- Always branch from `origin/main` and open every PR directly against `main`.
- Never stack PRs onto long-lived integration or feature branches unless the user explicitly requests a stacked branch.
- Never merge a PR with code, build, or test changes while required CI checks (`Linux (default)`, `Linux (asan-ubsan)`) are pending, failing, or behind `main`.
- Pure docs or agent-rule PRs (`docs/`, `.agents/`, `openspec/`, `*.md` only — zero code, build, or CI workflow changes) do not need a full C++ CI run; `.github/workflows/ci.yml` fast-passes the required `Linux (default)` and `Linux (asan-ubsan)` checks in seconds so they can merge immediately.

## Constraints

- Do not build locally or run tests locally unless explicitly required
  for the task. Write the tests; CI runs them. "Explicitly required" means
  the ticket or the user says so in so many words — a general "verify your
  work" acceptance criterion does not count.
- Design for testability from the start: pure logic/state/DSP behind
  deterministic, hardware-independent seams; keep a headless execution seam
  so everything is unit/integration/system-testable without audio, MIDI, or a
  display server. No heap allocation or locks on the real-time audio thread.
- Whenever user-facing behaviour, keybindings, Ex-commands, or workflows
  change, update BOTH `docs/wiki/` and the task-based docs
  (`docs/index.md`, `docs/keywords.md`, `docs/workflows/`), plus `README.md`
  links. Never update only one.
- Use Mermaid diagrams (never ASCII art) in documentation, specs, and wiki.
- Pair every implementation group with automated verification (unit,
  integration, headless soak, deterministic regression, sanitizers as
  applicable) before treating work as complete. Write the verification;
  do not execute it locally unless the task explicitly requires a local
  run — CI executes it.
