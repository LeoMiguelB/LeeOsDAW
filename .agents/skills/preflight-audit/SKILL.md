---
name: preflight-audit
description: Mandatory mechanical checklists for pre-implementation gap checks, pre-PR/pre-merge audits, and CI root-cause analysis. Designed to give low-thinking models high reliability and prevent skipping wireframes, spikes, docs, or edge cases. Use before implementing any ticket or OpenSpec change, before opening or merging any PR, and when diagnosing test or CI failures.
license: MIT
metadata:
  author: project
  version: "1.0"
  references: "golden-patterns, verification-boundary, ticket-format, openspec"
---

# Preflight & Audit Skill

This skill replaces open-ended "pause if unclear" guidance with **rigid, mechanical forms**. Fill every field literally. Do not skip fields or summarize them away.

---

## Part 1: Pre-Implementation Gate (Run BEFORE Editing Any Source File)

Before writing or editing any code for a ticket or OpenSpec change, fill out the form below in full.

```markdown
### Pre-Implementation Gate

- **Ticket / Change:** #<number> / <openspec-change-name>
- **Type:** `fix` | `feat` | `ui` | `refactor` | `perf` | `spike` | `poc` | `chore`
- **Target base branch:** `main` (always `main` unless the user explicitly requested another base branch; verified: YES / NO)
- **PR expected?:** YES / NO / ASK (always ASK for `spike` and `poc`)
- **Explicit approval gates in ticket/spec:** <quote any wireframe, mockup, design review, or "discuss first" requirement — or `NONE`>
- **Approval status:** APPROVED / PENDING / N/A
- **Target files to edit/create:**
  - `<path>`
- **Golden Pattern exemplar (`.agents/references/golden-patterns.md`):** `<path:line>`
- **Subsystem usability invariants (`.agents/references/verification-boundary.md`):**
  - Affected subsystems: `<Transport/Recording | Audio/Export | UI/Focus | Keybindings | State/Persistence>`
  - Applicable invariants (copied verbatim, or `N/A` with reason): <list>
- **Human-Only verification required?:** `NONE` | `YES` (list boundary reason + 3–5 step Human Smoke Script)
- **RT-safety & early-return paths (for `src/engine/` changes):**
  - All early-return paths checked (e.g. `activePlan == nullptr`, offline vs realtime): <list or `N/A`>
  - Zero heap allocation / zero locks on audio thread: YES / N/A
- **Docs targets affected:** `docs/wiki/`, `docs/index.md`, `docs/keywords.md`, `docs/workflows/`, `README.md` (list each as `UPDATE` or `N/A`)
- **Material open questions (user-facing / scope / architecture only):**
  - <list ONLY unresolved decisions that materially affect user-facing behaviour, UI/wireframes, public contracts/formats, ticket scope (`spike`/`poc`/PR), or base branch — or `NONE`>
  - <DO NOT list low-level implementation details here (internal method names, reusing existing interfaces, test triggers/fixtures, sensible default thresholds/flags, CI step options). Decide those using repo conventions + `golden-patterns.md` and record them as settled decisions in `design.md`.>
```

### Hard Stop Rules (No Exceptions)

You **MUST STOP before editing any source file** and present the filled form + concise questions/options to the user if **ANY** of the following is true:

1. **Type is `spike`:** Produce research findings and a proposed design only. Never implement production code or open a PR without explicit user sign-off.
2. **Type is `poc`:** Confirm with the user whether they want a local-only branch/build or a PR, and whether a follow-up feature ticket should wait for POC feedback.
3. **Explicit approval gate is `PENDING`:** For example, a ticket requires a UI wireframe or architecture decision. Present the wireframe (using Mermaid or concrete layout spec) and wait for approval before coding.
4. **Type is `feat` or `ui` and OpenSpec design has not yet been approved by the user** (even when running on a low-thinking model with no high-thinking model available). When there are no material open questions, ask only for a simple plan approval — do not invent low-level implementation questions.
5. **Target base branch is not `main`** (without explicit user instruction) or is `NO` (unverified).
6. **Material open questions is not `NONE`.**

Only clear-cut `fix` or `chore` tickets with `Approval status: N/A` (or `APPROVED`), verified base branch, and `Material open questions: NONE` may proceed directly to implementation.

### Decide Yourself vs Ask the User

Low-thinking models must **not** escalate routine engineering choices as open questions.

- **Decide yourself** (record as settled decisions in `design.md`, matching existing code and `golden-patterns.md`):
  - Reusing an existing interface/method vs adding a redundant alias
  - Internal helper/file/symbol names and private struct layout
  - How automated tests set up fixtures or trigger an existing UI/engine state
  - Sensible default thresholds, tolerances, or opt-in flags that keep existing tests passing
  - Standard CI/build plumbing options (e.g. artifact upload flags, matching existing presets)
- **Ask the user** (put in `Material open questions` / `Approvals & Open Questions`):
  - Ambiguous user-facing behaviour, keybindings, Ex-commands, or UI layout/wireframes
  - Ticket scope boundaries, `spike`/`poc` deliverables, or whether a PR is wanted
  - Unverified or conflicting target base branch
  - Breaking changes to public APIs, file formats, or conflicting acceptance criteria

---

## Part 2: Pre-PR / Pre-Merge Audit (Run BEFORE Opening or Merging Any PR)

Before running `gh pr create` or `gh pr merge`, fill out every table below. If **any** required item is `BLOCKED` or `MISSING`, **do not open or merge the PR** — fix it or escalate to the user first.

### 1. Ticket Acceptance Criteria Audit

Quote every `- [ ]` acceptance criterion from the GitHub issue verbatim:

| # | Acceptance Criterion (verbatim) | Status | Evidence (`file:line`, test name, or user approval link) |
|---|---------------------------------|--------|----------------------------------------------------------|
| 1 | ...                             | PASS / BLOCKED | ... |

### 2. Usability & Verification Boundary Audit (`.agents/references/verification-boundary.md`)

| Check | Status | Details / Evidence |
|-------|--------|--------------------|
| Applicable subsystem usability invariants tested in CI | PASS / BLOCKED / N/A | `<test file:test name>` |
| Permanently Human-Only boundary touched? | NONE / AWAITING HUMAN SMOKE | If `AWAITING HUMAN SMOKE`, paste the 3–5 step Human Smoke Script into the PR body; never claim agent-verified for human-only items |

### 3. Documentation Audit (All 5 Targets)

| Target | Status | Details / Reason if N/A |
|--------|--------|-------------------------|
| `docs/wiki/` | UPDATED / N/A | |
| `docs/index.md` | UPDATED / N/A | |
| `docs/keywords.md` | UPDATED / N/A | |
| `docs/workflows/` | UPDATED / N/A | |
| `README.md` | UPDATED / N/A | |

### 4. Branch, Scope & CI Audit

- **PR base branch:** `main` — targets `main` directly (not a long-lived integration branch) unless explicitly requested by the user? `YES` / `MISMATCH`
- **Ticket type allows PR/merge:** `YES` (`spike`/`poc` explicitly approved if applicable)
- **Automated tests written:** `<test file paths>` (no local build/run unless explicitly required)
- **CI checks (for merge only):** All required checks green? `YES` / `FAILING` / `PENDING` / `N/A (docs/agent-rules-only PR — no code, build, or CI workflow changes)`

---

## Part 3: CI / Test Failure Root-Cause Gate

When asked to investigate or determine the cause of a failing test or CI check:

1. **Read the CI log** to get the exact failing test name, file, line, and assertion.
2. **Read the failing test code** around that line to see what setup and inputs it uses.
3. **Read the production code path** exercised by that test — trace initialization, branches, and **early returns** until you find the exact line causing the wrong value or crash.
4. **Report all three together:**
   - Failing test & assertion (`tests/...:<line>`)
   - Exact production root cause (`src/...:<line>` and why it happens)
   - Minimal proposed fix
5. **Never** stop at pasting the failing test assertion and asking "Want me to investigate why?"
6. If the user asked to determine the cause *before* making a fix, stop after step 4 and wait for approval.
