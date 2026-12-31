# LeeOsDAW Agents

This directory contains skills and configuration for the agent harness used in LeeOsDAW development.

## Skills

Skills are located in the `skills/` subdirectory and cover:
- Ticket creation (`create-ticket`)
- OpenSpec change management (`openspec-*`)
- Grilling and design review (`grilling`, `grill-me`)

## Constraint: Do Not Build Locally Unless Explicitly Required

**Guidance:** Do not build locally unless explicitly required for the task. Implementation details and code changes are kept in OpenSpec change artifacts and the GitHub issue body only. The GitHub issue should remain concise, focusing on the problem/summary, while full implementation details reside in the OpenSpec change artifacts (proposal.md, design.md, tasks.md, etc.).

This ensures:
- GitHub issues stay concise and changelog-style
- Implementation details are not duplicated in ticket bodies
- OpenSpec change artifacts serve as the single source of truth for design and tasks
- Development can proceed against OpenSpec specs without polluting issue tracking

## Workflow

1. **Create ticket** → `create-ticket` skill generates GitHub issue
2. **Create OpenSpec change** → `openspec propose` creates planning artifacts
3. **Develop** → Code against OpenSpec specs; keep impl details in change artifacts
4. **Close** → Close issue, archive OpenSpec change if appropriate