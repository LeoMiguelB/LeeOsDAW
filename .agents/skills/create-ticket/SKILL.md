---
name: create-ticket
description: Create GitHub issues for this project using changelog-style format. Tickets stay concise in the issue; full implementation details remain in separate specification artifacts. Do not build locally or run tests locally unless explicitly required for the task (in so many words; a general "verify your work" criterion does not count) - write the tests, CI runs them; implementation details and code changes are kept in OpenSpec change artifacts and the GitHub issue body only.
allowed-tools: Bash(gh:*)
license: MIT
compatibility: Requires GitHub CLI (gh).
metadata:
  author: project
  version: "1.0"
  references: "ticket-creation-pattern"
---

# Create Ticket Skill

This skill creates GitHub issues for the LeeOsDAW project in the structured format defined in `references/ticket-format.md`. The issue itself must explain the problem, expected behaviour, scope, and acceptance criteria; design detail lives in the corresponding OpenSpec change. Very small fixes may include implementation notes directly in the ticket.

## How It Works

### Ticket Format (GitHub Issue Body)

Full template and rules: `references/ticket-format.md`. In short:

```markdown
# <Imperative title naming the user-visible symptom or outcome>

**Type:** `fix` / `feat` / `perf` / `refactor` / `ui` / `chore`
**Area:** `<brief scope>`
**Status:** `ready for implementation` / `in-progress` / `under-review` / `blocked`

## Problem
<What happens today; repro steps for bugs; evidence links>

## Expected behaviour
<What should happen instead>

## Scope / ## Out of scope
<In-scope bullets; explicit non-goals>

## Acceptance criteria
- [ ] <Testable conditions, including the proving test>

## Implementation notes   (optional — tiny fixes only)

## Evidence
- `<path>:<line>` — <what it shows>

```

### What Goes in GitHub Issue
- Type/area/status classification (labels: `fix`→`bug`, `feat`→`enhancement`, docs `chore`→`documentation`)
- Problem (with repro/evidence), Expected behaviour, Scope / Out of scope, Acceptance criteria checklist
- Implementation notes only for very small, clear-cut fixes; otherwise design detail stays in the OpenSpec change
- *A one-line summary alone is not a ticket*
- Keep PII out of issue bodies. Before publishing, consider a local automated redaction scan (for example, Microsoft Presidio) for drafts or log excerpts; configure/customize detection for user-specific paths and identifiers, then manually review the result. Automated detection can miss sensitive text, so this does not replace the PII rules in `references/ticket-format.md`.

### Agent workflow rules
- **Ticket intake:** when picking up a ticket, always start with OpenSpec — explore → propose → implement (apply) — and link the change back into the issue. Reference workflow, not an exhaustive script; deviate only with a stated reason.
- **Model selection:** highest-capability/highest-thinking model for planning, brainstorming, exploration, design, and grilling; cheapest/lowest-thinking model for clear-cut implementation following a settled spec. (Also in `.agents/README.md` and `openspec/config.yaml`.)

### Workflow (UPDATED - STRICT RULE WITH GITHUB PUSH)

**Whenever you reference a bug, feature, or code change, you MUST also create a ticket:**

**Option A: Create ticket first (only supported workflow)**
1. **Create GitHub issue** → Run: `gh issue create --title "<Title>" --body-file <file> --label bug|enhancement|documentation` (map Type → real GitHub label; see `references/ticket-format.md`)
2. **Create OpenSpec change when picked up** → Always start with explore, then propose: `openspec-explore`, then `openspec-propose` to create `openspec/changes/<change-name>/` with proposal.md, design.md, etc., then implement
3. **Link issue to OpenSpec** → After OpenSpec change is created, reference `openspec/changes/<change-name>` in an issue comment (no dedicated field in the issue body)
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

### Automatic Enforcement

- Any subagent or code review that references a bug/feature MUST see an associated ticket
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

### Step 1: Grilling Phase (Required - Before Ticket Creation)

**The grilling skill MUST be invoked before creating any ticket** to ensure shared understanding of the requirement. This step clarifies:

1. **What aspect of performance to track** - CPU Usage, Latency, DSP Operations, Plugin Performance, Frame Rate/UI Performance, Transport/Playback, or Other
2. **Tracking granularity level** - High-level, Per-track, Per-plugin, or Per-buffer
3. **Data display/export method** - Real-time dashboard, Post-session report, Export to file, or Integration with DAW meters

The grill session produces a summarized understanding that directly feeds into the ticket creation. Each answer is mapped to the ticket fields below.

**To run grilling:** Invoke the `grill` skill with the performance tracking questions.

### Step 2: Ticket Creation Phase

After the grilling phase produces clarified requirements, create the GitHub issue with these parameters:

1. **Type** - From quick reference: `fix`, `feat`, `perf`, `refactor`, `ui`, `chore`
   - Map from grill: The aspect selected determines the type (e.g., "Latency" → `perf`)
2. **Area** - Brief scope category: `plugins`, `transport`, `mixer`, `piano-roll`, `ui`, `audio-engine`, etc.
   - Map from grill: Based on the component being tracked
3. **Problem / Expected / Scope / Acceptance criteria** - Expand the grill answers into the structured sections in `references/ticket-format.md`; a one-line summary alone is not a ticket
4. **OpenSpec link** - Not a body field; reference the change in an issue comment once it exists

### Example Workflow

```bash
# 1. Start grilling phase (invoked via skill)
#    Q1: What aspect? → Latency
#    Q2: Granularity? → High-level
#    Q3: Display/export? → Export to file

# 2. Create ticket with clarified details
gh issue create \
  --title "Performance tracking system - latency monitoring" \
  --body-file <file-in-template-format> \
  --label enhancement
# Body follows references/ticket-format.md: Type/Area/Status header, Problem,
# Expected behaviour, Scope, Out of scope, Acceptance criteria, Evidence.
```

### Ticket Reference

The created ticket ID (e.g., #10) should be referenced in any subsequent code changes, PRs, or OpenSpec proposals. The grill summary details are kept in the OpenSpec change artifacts, not the GitHub issue body.

### Verification

- Any subagent referencing a bug/feature MUST see an associated ticket
- The grill answers should be documented in the OpenSpec change when created
- Ticket references are checked during PR validation

### Example: Ticket Creation (via gh)

```bash
# Create the GitHub issue first (OpenSpec change comes after):
gh issue create \
  --title "Keyboard input doesn't register after closing plugin editor and toggling play mode" \
  --body-file <file-in-template-format> \
  --label bug
# Body follows references/ticket-format.md: repro in Problem, Evidence file:line.
```

### Example: Using the Skill

```bash
# Create ticket - OpenSpec change will be created when work begins:
create ticket:
  type: fix
  area: plugins
  summary: Keyboard input doesn't register after closing plugin editor and toggling play mode
```