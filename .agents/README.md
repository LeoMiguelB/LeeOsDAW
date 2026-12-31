# LeeOsDAW Agents

This directory contains skills and configuration for the agent harness used in LeeOsDAW development.

## Skills

Skills are located in the `skills/` subdirectory and cover:
- Ticket creation (`create-ticket`)
- OpenSpec change management (`openspec-*`)
- Grilling and design review (`grilling`, `grill-me`)

## Constraint: Do Not Build Locally Unless Explicitly Required

**Guidance:** Do not build locally unless explicitly required for the task. GitHub issues carry the problem, expected behaviour, scope, and acceptance criteria (see `skills/create-ticket/references/ticket-format.md`); OpenSpec change artifacts hold the design and task detail. Very small fixes may include concrete implementation notes directly in the ticket, since a full OpenSpec change would be disproportionate.

This ensures:
- Anyone reading a ticket understands the issue without hunting through OpenSpec artifacts
- OpenSpec change artifacts remain the single source of truth for design and tasks
- Development proceeds against OpenSpec specs without polluting issue tracking

## Agent Rules

- **Model selection:** Use the highest-capability, highest-thinking model for any planning, brainstorming, exploration, design, or grilling task. For clear-cut implementation work that follows an already-settled spec, use the cheapest, lowest-thinking model that can do it reliably.
- **Ticket intake:** When picking up a ticket, always start with the OpenSpec process — explore, then propose, then implement (apply). This is the reference workflow, not an exhaustive script; add or skip steps only with a stated reason. The same rule lives in `openspec/config.yaml` `context`, so every OpenSpec artifact inherits it.

## Workflow

1. **Create ticket** → `create-ticket` skill generates GitHub issue
2. **Create OpenSpec change** → `openspec propose` creates planning artifacts
3. **Develop** → Code against OpenSpec specs; keep impl details in change artifacts
4. **Close** → Close issue, archive OpenSpec change if appropriate