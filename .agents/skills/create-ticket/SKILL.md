---
name: create-ticket
description: Create GitHub issues for this project using changelog-style format. Tickets stay concise in the issue; full implementation details remain in openspec/changes/ when created.
allowed-tools: Bash(gh:*), Bash(openspec:*)
license: MIT
compatibility: Requires GitHub CLI (gh) and OpenSpec.
metadata:
  author: project
  version: "1.0"
  references: "ticket-creation-pattern"
---

# Create Ticket Skill

This skill creates GitHub issues for the LeeOsDAW project using a concise changelog-style format. Each ticket references its corresponding OpenSpec change, keeping implementation details in the OpenSpec artifacts and only the summary/scope in the GitHub issue.

## How It Works

### Ticket Format (GitHub Issue Body)

```markdown
# <Title>

**Type:** `<fix>` / `<feat>` / `<perf>` / `<refactor>` / `<ui>` / `<chore>`  
**Area:** `<brief scope>`  
**Summary:** `<concise description of the issue/change>`

**OpenSpec Change:** `openspec/changes/<change-name>`  
**Status:** `ready for implementation` / `in-progress` / `under-review` / `blocked`
```

### What Goes in GitHub Issue (Concise)
- Type/area classification
- Short summary (the "what")
- OpenSpec change reference (optional if change not yet created)
- Status tracking

### Workflow (UPDATED - STRICT RULE WITH GITHUB PUSH)

**Whenever you reference a bug, feature, or code change, you MUST also create a ticket:**

**Option A: Create ticket first, then OpenSpec change (recommended)**
1. **Create GitHub issue** → Run: `gh issue create --title "<Title>" --body "< formatted body >" --label "<type>" --label "<area>"`
2. **Create OpenSpec change later** → When actually working on the ticket, run `openspec propose` to create `openspec/changes/<change-name>/` with proposal.md, design.md, etc.
3. **Link issue to OpenSpec** → After OpenSpec change is created, add `**OpenSpec Change:** openspec/changes/<change-name>` to the issue body
4. **Develop** → Code against OpenSpec specs; keep impl details in the change artifacts
5. **Update OpenSpec** → As you implement, update design.md, add tasks, etc.
6. **Close** → When done, close the GitHub issue; OpenSpec change can be archived
7. **Push to GitHub** → Push code changes and update the issue:
   ```bash
   # Stage and commit all changes
   git add .
   git commit -m "fix: description of the change [issue #XX](URL)"
   
   # Push to your branch
   git push origin your-branch-name
   
   # Optionally create a PR if working in a fork/branch
   # gh pr create --title "..." --body "..." --base main --head your-branch
   ```

**Option B: Create OpenSpec change first** (traditional flow)
1. **Create/OpenSpec change first** → `openspec/changes/<name>/` with proposal.md, design.md, etc.
2. **Create GitHub issue via `gh`** → Include `**OpenSpec Change:** openspec/changes/<change-name>` in the issue body
3. **Develop** → Code against OpenSpec specs; keep impl details in the change artifacts
4. **Update OpenSpec** → As you implement, update design.md, add tasks, etc.
5. **Close** → When done, close the GitHub issue; OpenSpec change can be archived
6. **Push to GitHub** → Push code changes and update the issue:
   ```bash
   # Stage and commit all changes
   git add .
   git commit -m "fix: description of the change [issue #XX](URL)"
   
   # Push to your branch
   git push origin your-branch-name
   
   # Optionally create a PR if working in a fork/branch
   # gh pr create --title "..." --body "..." --base main --head your-branch
   ```

### Automatic Enforcement

- Any subagent or code review that references a bug/feature MUST see an associated OpenSpec change and ticket (if one has been created for the work)
- If no OpenSpec change exists yet for a ticket, that's acceptable - it will be created when work begins on the ticket
- Ticket references are checked during PR validation

### Kanban Board Workflow

Tickets move through the following columns on the GitHub Projects board:

1. **Backlog** → Newly created ticket (status: `ready for implementation`)
2. **Ready** → When OpenSpec change is created and ticket is refined (status may change to `in-progress`)
3. **In Progress** → When work begins on the ticket (status: `in-progress`); developer starts coding against OpenSpec specs
4. **In Review** → When PR is submitted and pending review (status: `under-review`); PR link should be added to issue body
5. **Done** → When implementation is complete, verified, and issue is closed; OpenSpec change can be archived

**Moving tickets between columns:**
- When creating a new ticket: start in `Backlog` column
- When OpenSpec change is created: move to `Ready` column
- When development starts: move to `In Progress` column
- When PR is opened: add PR link to issue body and move to `In Review` column
- When PR is merged and verified: move to `Done` column and close the GitHub issue

**Agent responsibility:**
- Any subagent referencing a bug/feature must ensure a ticket exists
- When starting work on a ticket, update its column and status
- When submitting a PR, link the PR in the issue body and update status to `under-review`
- When work is complete, close the issue and archive the OpenSpec change if appropriate

## Usage

When creating a ticket, provide:

1. **Type** - From quick reference: `fix`, `feat`, `perf`, `refactor`, `ui`, `chore`
2. **Area** - Brief scope category: `plugins`, `transport`, `mixer`, `piano-roll`, `ui`, `audio-engine`, etc.
3. **Summary** - Concise description (max ~100 chars, changelog-style)
4. **OpenSpec Change** - Name of existing change, or omit if OpenSpec change not yet created (it will be created when work begins on the ticket)

### Example: Ticket Creation (via gh)

```bash
# Create the GitHub issue first (OpenSpec change can come later):
gh issue create \
  --title "Keyboard input doesn't register after closing plugin editor and toggling play mode" \
  --body "# Keyboard input doesn't register after closing plugin editor and toggling play mode

**Type:** fix  
**Area:** plugins  
**Summary:** QWERTY keyboard input fails after closing plugin editor and entering play mode  

**OpenSpec Change:** openspec/changes/keyboard-focus-after-plugin-close  
**Status:** ready for implementation
```

### Example: Using the Skill

```bash
# Create ticket - OpenSpec change can be omitted (will be created when work begins):
create ticket:
  type: fix
  area: plugins
  summary: Keyboard input doesn't register after closing plugin editor and toggling play mode
```