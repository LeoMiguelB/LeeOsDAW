---
name: pull-tickets
description: Pull open tickets from the GitHub issues list, show an interactive multi-select form so the user can choose which ones to work on, then spin up one subagent per selected ticket. Use when the user asks to pull in tickets, list GitHub issues to pick from, select tickets or issues to work on, or fan out work across open GitHub issues.
allowed-tools: Bash(gh:*), Bash(git:*), Bash(python3:*)
license: MIT
compatibility: Requires GitHub CLI (gh) authenticated for the repository, Python 3, and a harness with a multi-select question tool plus subagents (e.g. OpenCode/T3 Code).
metadata:
  author: project
  version: "1.0"
  references: "ticket-format, openspec ticket intake"
---

# Pull Tickets Skill

Fetches the open GitHub issues list, presents a **multi-select interactive form**, and launches **one subagent per selected ticket** to work them in parallel using the repository's OpenSpec ticket-intake workflow.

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

### 3. Spawn one subagent per selected ticket

For each selected ticket number, read the full issue first:

```bash
gh issue view <number> --json number,title,body,labels,comments,url
```

Then launch **one subagent per ticket**, in parallel when the harness supports
it (async/background delegation). Follow the harness's orchestration rules and
give each child its own isolated checkout where possible (e.g. a dedicated git
worktree or `delegate_task` with worktree isolation, on a branch like
`ticket-<number>-<short-slug>`). Never point two ticket subagents at the same
working tree.

If the user selected more than 4 tickets, confirm whether to start all of them
at once or in batches (default: batches of 4) instead of spawning an unbounded
swarm.

Each subagent prompt must include:

- **The ticket**: number, title, URL, labels, and the full issue body. Note any
  existing `openspec_changes` found by the script.
- **Working agreement**:
  - Work only on this ticket; do not reset or discard existing uncommitted
    work. If an OpenSpec change already exists for it, continue that change
    instead of creating a duplicate.
  - Follow `AGENTS.md`, `.agents/README.md`, and `openspec/config.yaml`:
    ticket intake is **explore → propose → implement (apply)**, then link the
    OpenSpec change back in an issue comment. Deviate only with a stated reason.
  - Update the issue status to `in-progress` and move it on the project board
    if tooling is available; keep the issue body/comments updated with the
    change name, branch, PR link, and final status.
  - Do not build locally or run tests locally unless the task explicitly
    requires it (in so many words; a general "verify your work" criterion
    does not count). Design for testability and pair each implementation
    group with automated verification
    (unit/integration/headless/system/sanitizer as applicable) — write the
    tests, CI runs them.
  - If user-facing behaviour, keybindings, Ex-commands, or workflows change,
    update BOTH `docs/wiki/` and the task-based docs (`docs/index.md`,
    `docs/keywords.md`, `docs/workflows/`), plus `README.md` links.
  - Model selection per repository rules: highest-capability/highest-thinking
    model for planning/exploration/design; cheapest/lowest-thinking model for
    clear-cut implementation following a settled spec.
  - Commit on the ticket branch, push, and open a PR referencing the issue
    when the work is ready. Update the issue to `under-review`.
  - Report back: issue number, OpenSpec change name, branch/worktree, PR URL
    (if any), verification written (and run only if explicitly required),
    and any blocker or question for the user.

### 4. Track and report

Keep a mapping of ticket → subagent/thread → branch/worktree → status, and
report it to the user after launching. Relay any subagent questions or blockers
back to the user; do not mark a ticket done until its work is verified and its
PR/issue state is updated.
