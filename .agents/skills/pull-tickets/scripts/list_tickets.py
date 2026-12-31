#!/usr/bin/env python3
"""List open GitHub issues as ticket metadata for the pull-tickets skill.

Parses the structured ticket body (Type/Area/Status), labels, and discovers
any OpenSpec change directories that already reference each issue.

Usage:
    list_tickets.py                 # human-readable table
    list_tickets.py --json          # JSON array of ticket objects
    list_tickets.py --options       # JSON payload for a multi-select question form
    list_tickets.py --label bug     # filter by label (repeatable)
"""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

FIELD_RE = re.compile(
    r"^\s*\*\*(Type|Area|Status):\*\*\s*`?([^`\n]+?)`?\s*$",
    re.IGNORECASE | re.MULTILINE,
)
TEXT_SUFFIXES = {".md", ".yaml", ".yml", ".txt"}


def run_gh(args: list[str]) -> list[dict]:
    proc = subprocess.run(
        ["gh", *args],
        capture_output=True,
        text=True,
        check=False,
    )
    if proc.returncode != 0:
        sys.stderr.write(proc.stderr or proc.stdout or "gh command failed\n")
        raise SystemExit(proc.returncode)
    output = proc.stdout.strip()
    return json.loads(output) if output else []


def parse_fields(body: str) -> dict[str, str | None]:
    """Extract ticket metadata fields from the issue body."""
    fields: dict[str, str | None] = {"type": None, "area": None, "status": None}
    for name, value in FIELD_RE.findall(body or ""):
        fields[name.lower()] = value.strip()
    return fields


def find_openspec_changes(repo_root: Path, issue_number: int, body: str) -> list[str]:
    """Return OpenSpec change directory names that reference this issue."""
    changes_dir = repo_root / "openspec" / "changes"
    if not changes_dir.is_dir():
        return []

    pattern = re.compile(rf"(?<![0-9A-Za-z_])#{issue_number}\b")
    matches: list[str] = []
    for change in sorted(changes_dir.iterdir()):
        if not change.is_dir() or change.name == "archive":
            continue
        for path in change.rglob("*"):
            if not path.is_file() or path.suffix.lower() not in TEXT_SUFFIXES:
                continue
            try:
                text = path.read_text(encoding="utf-8", errors="ignore")
            except OSError:
                continue
            if pattern.search(text):
                matches.append(change.name)
                break
    return matches


def fetch_tickets(
    repo: str | None,
    limit: int,
    labels: list[str],
) -> list[dict]:
    args = [
        "issue",
        "list",
        "--state",
        "open",
        "--limit",
        str(limit),
        "--json",
        "number,title,url,body,labels,assignees,updatedAt",
    ]
    if repo:
        args.extend(["--repo", repo])
    for label in labels:
        args.extend(["--label", label])

    raw = run_gh(args)
    repo_root = Path.cwd()
    tickets: list[dict] = []
    for issue in raw:
        fields = parse_fields(issue.get("body", ""))
        tickets.append(
            {
                "number": issue["number"],
                "title": issue["title"],
                "url": issue["url"],
                "labels": [label["name"] for label in issue.get("labels", [])],
                "assignees": [a.get("login", "") for a in issue.get("assignees", [])],
                "updated_at": issue.get("updatedAt"),
                "type": fields["type"],
                "area": fields["area"],
                "status": fields["status"],
                "openspec_changes": find_openspec_changes(
                    repo_root, issue["number"], issue.get("body", "")
                ),
            }
        )
    return tickets


def option_for(ticket: dict) -> dict[str, str]:
    title = ticket["title"].strip()
    if len(title) > 72:
        title = title[:71].rstrip() + "…"
    meta = [
        ticket["type"] or "untyped",
        ticket["area"] or "no area",
        ticket["status"] or "no status",
    ]
    labels = ", ".join(ticket["labels"]) or "none"
    changes = ", ".join(ticket["openspec_changes"]) or "none"
    description = (
        f"{' / '.join(meta)} · labels: {labels} · OpenSpec: {changes}"
    )
    if ticket["assignees"]:
        description += f" · assigned: {', '.join(ticket['assignees'])}"
    return {"label": f"#{ticket['number']} {title}", "description": description}


def print_table(tickets: list[dict]) -> None:
    if not tickets:
        print("No open issues found.")
        return
    for ticket in tickets:
        meta = " / ".join(
            [
                ticket["type"] or "untyped",
                ticket["area"] or "no area",
                ticket["status"] or "no status",
            ]
        )
        labels = ", ".join(ticket["labels"]) or "-"
        changes = ", ".join(ticket["openspec_changes"]) or "-"
        print(
            f"#{ticket['number']}  {ticket['title']}\n"
            f"    {meta} | labels: {labels} | OpenSpec: {changes} | {ticket['url']}"
        )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", help="GitHub repo as OWNER/REPO")
    parser.add_argument("--limit", type=int, default=50, help="Maximum issues to fetch")
    parser.add_argument("--label", action="append", default=[], help="Filter by label")
    output = parser.add_mutually_exclusive_group()
    output.add_argument("--json", action="store_true", help="Print ticket JSON array")
    output.add_argument(
        "--options",
        action="store_true",
        help="Print question-form payload for multi-select ticket selection",
    )
    args = parser.parse_args()

    tickets = fetch_tickets(args.repo, args.limit, args.label)

    if args.json:
        print(json.dumps(tickets, indent=2))
    elif args.options:
        payload = {
            "question": "Select the tickets to work on:",
            "header": "Select tickets",
            "multiple": True,
            "options": [option_for(ticket) for ticket in tickets],
        }
        print(json.dumps(payload, indent=2))
    else:
        print_table(tickets)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
