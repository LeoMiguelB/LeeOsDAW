---
name: pull-tickets
description: Pull open tickets from the GitHub issues list, show an interactive multi-select form so the user can choose which ones to work on, then spin up one subagent per selected ticket. Use when the user asks to pull in tickets, list GitHub issues to pick from, select tickets or issues to work on, or fan out work across open GitHub issues.
allowed-tools: Bash(gh:*), Bash(git:*), Bash(python3:*)
license: MIT
compatibility: Requires GitHub CLI (gh) authenticated for the repository, Python 3, and a harness with a multi-select question tool plus subagents (e.g. OpenCode/T3 Code).
metadata:
  author: project
  version: "1.1"
  references: "ticket-format, openspec ticket intake, preflight-audit, golden-patterns"
---

# Pull Tickets Skill

Fetches the open GitHub issues list, presents a **multi-select interactive form**, and launches **one subagent per selected ticket** to work them in parallel using the repository's two-stage OpenSpec ticket-intake workflow.

## Steps

### 1. Fetch open tickets

From the repository root, run:

```bash
python3 .agents/skills/pull-tickets/scripts/list_tickets.py --options --limit 50
```

- Pass `--repo OWNER/REPO` if not in the target repo checkout.
- Pass `--label <label>` (repeatable) to pre-filter (e.g. only `bug` or `enhancement`).
- The script ignores pull requests (`gh issue list` default), parses each
  ticket's `Type` / `Area` / `Status` fields, labels, assignees, and detects
  any existing `openspec/changes/<name>/` that already references the issue.
- If you also need raw data for the summary, run with `--json`.
- If the command fails (not authenticated, wrong repo), show the error and stop.

If there are **no open issues**, say so and stop — do not open an empty form.

### 2. Show the multi-select interactive form

Use the harness's question tool with the script's `--options` payload: a single
question with `multiple: true` and one option per ticket. Keep the `label` and
`description` produced by the script so the user sees ticket number, title,
type/area/status, labels, and any existing OpenSpec change.

- Do **not** start any work until the user submits their selection.
- If the user cancels or selects nothing, stop and say no tickets were selected.
- If there are more than ~25 open issues, first ask a scoping question (which
  label/type, or which batch) and then show the multi-select form for that
  subset — never silently drop issues.
- If the harness has no multi-select question tool, print the table
  (`list_tickets.py` without `--options`) and ask the user to reply with the
  ticket numbers they want.

### 3. Spawn one subagent per selected ticket (Two-Stage Gate)

For each selected ticket number, read the full issue first:

```bash
gh issue view <number> --json number,title,body,labels,comments,url
```

Always branch every ticket worktree from `origin/main` and target `main`
directly for every PR. Never stack PRs onto long-lived integration or feature
branches unless the user explicitly requests a different base branch.

Then launch **one subagent per ticket**, in parallel when the harness supports
it (async/background delegation). Follow the harness's orchestration rules and
give each child its own isolated checkout where possible (e.g. a dedicated git
worktree or `delegate_task` with worktree isolation, on a branch like
`ticket-<number>-<short-slug>`). Never point two ticket subagents at the same
working tree.

If the user selected more than 4 tickets, confirm whether to start all of them
at once or in batches (default: batches of 4) instead of spawning an unbounded
swarm.

#### Model routing & low-thinking fallback

- **Stage 1 — Intake, Explore, Propose & User Gate:**
  - When a high-thinking model is available, delegate Stage 1 to the
    highest-capability, highest-thinking model via `delegate_task`
    `target.model`.
  - **When only low-thinking models are available**, still run Stage 1 using
    the `preflight-audit` skill's **Pre-Implementation Gate** — never skip
    straight to coding.
  - Stage 1 classifies the ticket (`spike`, `poc`, `feat`, `ui`, `fix`,
    `chore`), fills out the `preflight-audit` Pre-Implementation Gate form,
    writes OpenSpec planning artifacts (`proposal`, `specs`, `design`, `tasks`)
    citing `.agents/references/golden-patterns.md`, and **STOPS before editing
    source code** to present wireframes, material open questions, and POC/PR
    scope to the user. Decide low-level implementation, test, and CI details in
    `design.md` using existing interfaces and `golden-patterns.md` — never ask
    the user about internal naming, test trigger mechanics, default thresholds,
    or CI step flags. If no material open questions remain, ask only for a
    simple go/no-go approval of the plan.
  - **Exception:** Small, unambiguous `fix` or `chore` tickets with zero open
    questions, verified base branch, and no explicit approval gates (such as
    wireframes) may proceed directly from Stage 1 into Stage 2.
- **Stage 2 — Implement & Audit (after user approves Stage 1):**
  - Delegate Stage 2 to a low-thinking model (`delegate_task` `target.model`)
    to execute strictly against the approved, decision-free OpenSpec `design.md`
    and `tasks.md`.
  - Before opening a PR, the subagent MUST run the `preflight-audit`
    **Pre-PR / Pre-Merge Audit**.

Each subagent prompt must include:

- **The ticket**: number, title, URL, labels, and the full issue body. Note any
  existing `openspec_changes` found by the script and the **target base branch**.
- **Stage assignment**: Explicitly state whether this subagent is running
  `Stage 1 (Plan & Gate — STOP before coding unless trivial bug fix)` or
  `Stage 2 (Implement approved spec & Pre-PR Audit)`.
- **Working agreement**:
  - Work only on this ticket; do not reset or discard existing uncommitted
    work. If an OpenSpec change already exists for it, continue that change
    instead of creating a duplicate.
  - Follow `AGENTS.md`, `.agents/README.md`, `openspec/config.yaml`,
    `.agents/references/golden-patterns.md`, and the `preflight-audit` skill.
  - Respect ticket types:
    - `spike`: research/design report only — **never** implement production
      code or open a PR without explicit user sign-off.
    - `poc`: confirm with the user whether a PR is wanted or local-only.
    - Any ticket with an explicit approval gate (e.g. wireframe, design
      review): present it and **stop** until approved.
  - Update the issue status to `in-progress` and move it on the project board
    if tooling is available; keep the issue body/comments updated with the
    change name, branch, PR link, and final status.
  - Do not build locally or run tests locally unless the task explicitly
    requires it (in so many words; a general "verify your work" criterion does
    not count). Design for testability and pair each implementation group with
    automated verification (unit/integration/headless/system/sanitizer as
    applicable) — write the tests, CI runs them.
  - If user-facing behaviour, keybindings, Ex-commands, or workflows change,
    check and update all five documentation targets: `docs/wiki/`,
    `docs/index.md`, `docs/keywords.md`, `docs/workflows/`, and `README.md`.
  - For Stage 2, complete the `preflight-audit` **Pre-PR / Pre-Merge Audit**
    before committing, pushing, and opening a PR referencing the issue. Update
    the issue to `under-review`.
  - Report back: issue number, stage completed, OpenSpec change name,
    branch/worktree, Pre-Implementation Gate or Pre-PR Audit summary, PR URL
    (if any), verification written (and run only if explicitly required), and
    any blocker, wireframe, or question for the user.

### 4. Track, relay gates, and audit before merge

- Keep a mapping of ticket → stage → subagent/thread → branch/worktree → status,
  and report it to the user after launching.
- Relay every Stage 1 gate (wireframes, open questions, spike/POC scope) to the
  user and wait for approval before launching Stage 2.
- **Before merging any PR**, the parent orchestrator MUST independently verify
  the `preflight-audit` **Pre-PR / Pre-Merge Audit**: every issue acceptance
  criterion (verbatim), all five doc targets, PR targets `main` directly
  (unless explicitly overridden by user), and green CI. Never merge a PR with an unapproved gate or
  missing doc target.
- When diagnosing a CI failure, follow `preflight-audit` Part 3 (trace the
  failing production code path to its root cause before reporting).
