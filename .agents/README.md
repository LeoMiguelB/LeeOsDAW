# LeeOsDAW Agents

This directory contains skills and configuration for the agent harness used in LeeOsDAW development.

## Skills & References

Skills are located in the `skills/` subdirectory (auto-discovered by the harness) and cover:
- Ticket creation (`create-ticket`)
- Ticket pull & two-stage parallel fan-out (`pull-tickets`) — lists open GitHub issues, shows a multi-select form, runs Stage 1 planning/gates (stopping for user approval on spikes, POCs, features, UI, or open questions), then Stage 2 implementation
- Preflight & PR/merge audit (`preflight-audit`) — mandatory mechanical checklists (Pre-Implementation Gate, Pre-PR / Pre-Merge Audit, CI Root-Cause Gate) designed to keep low-thinking models reliable even when high-thinking models are unavailable
- OpenSpec change management (`openspec-*`)
- Grilling and design review (`grilling`, `grill-me`)

Shared references live in `references/`:
- `references/golden-patterns.md` — canonical LeeOsDAW code and test exemplars per subsystem plus the 5 documentation targets
- `references/verification-boundary.md` — CI-automatable vs permanently human-only verification boundary, mechanical subsystem usability invariants, and the Human-Only Smoke Script template

## Constraint: Do Not Build or Run Tests Locally Unless Explicitly Required

**Guidance:** Do not build locally or run tests locally unless explicitly required for the task. Write the tests; CI runs them. "Explicitly required" means the ticket or the user says so in so many words — a general "verify your work" acceptance criterion does not count. GitHub issues carry the problem, expected behaviour, scope, and acceptance criteria (see `skills/create-ticket/references/ticket-format.md`); OpenSpec change artifacts hold the design and task detail. Very small fixes may include concrete implementation notes directly in the ticket, since a full OpenSpec change would be disproportionate. Ticket bodies must contain no PII: no user home paths, usernames, hostnames, device names, or absolute local log paths — reference repo-relative paths and attach logs (or paste excerpts as comments) instead.

This ensures:
- Anyone reading a ticket understands the issue without hunting through OpenSpec artifacts
- OpenSpec change artifacts remain the single source of truth for design and tasks
- Development proceeds against OpenSpec specs without polluting issue tracking

## Agent Rules

- **Model selection:** Use the highest-capability, highest-thinking model for any planning, brainstorming, exploration, design, or grilling task. For clear-cut implementation work that follows an already-settled spec, use the cheapest, lowest-thinking model that can do it reliably.
- **Ticket intake:** When picking up a ticket, always start with the OpenSpec process — explore, then propose, then implement (apply). This is the reference workflow, not an exhaustive script; add or skip steps only with a stated reason. The same rule lives in `openspec/config.yaml` `context`, so every OpenSpec artifact inherits it.
- **Branching & PRs:** Always branch from `origin/main` and target `main` directly for every PR. Never stack PRs onto long-lived integration or feature branches unless the user explicitly requests it. Never merge while required CI checks are pending, failing, or behind `main`.

## Workflow

1. **Create ticket** → `create-ticket` skill generates GitHub issue
2. **Pick tickets** → `pull-tickets` lists open issues, opens a multi-select form, and spawns one subagent per selected ticket
3. **Create OpenSpec change** → `openspec propose` creates planning artifacts
4. **Develop** → Code against OpenSpec specs; keep impl details in change artifacts
5. **Close** → Close issue, archive OpenSpec change if appropriate