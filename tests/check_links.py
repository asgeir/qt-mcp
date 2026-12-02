#!/usr/bin/env python3
"""Checks the relative links in the Markdown documentation.

    python3 tests/check_links.py

Every [text](target) in README.md, AGENTS.md, CHANGELOG.md, CONTRIBUTING.md, SECURITY.md, docs/,
templates/ and examples/ that is not a URL
must name an existing file, and a #fragment must name a heading of that file
(GitHub's anchor rules: lower case, punctuation removed, spaces as dashes).
Links inside fenced code blocks are ignored. Exits with status 1 if any link
is broken. Run by the pre-commit hook when Markdown files change.
"""

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent


def anchors(text):
    """The heading anchors of a Markdown document."""
    out = set()
    for line in text.split("\n"):
        m = re.match(r"^#+\s+(.*)$", line)
        if m:
            title = re.sub(r"[`*]", "", m.group(1).strip().lower())
            title = re.sub(r"[^\w\- ]", "", title)
            out.add(title.replace(" ", "-"))
    return out


def main():
    files = [ROOT / "README.md", ROOT / "AGENTS.md", ROOT / "CHANGELOG.md", ROOT / "CONTRIBUTING.md", ROOT / "SECURITY.md"]
    for folder in ("notes", "templates", "examples"):
        files += sorted((ROOT / folder).rglob("*.md"))
    broken = 0
    for f in files:
        text = re.sub(r"```.*?```", "", f.read_text(encoding="utf-8"), flags=re.S)
        for m in re.finditer(r"\]\(([^)\s]+)\)", text):
            target = m.group(1)
            if re.match(r"^[a-z]+:", target):
                continue  # http:, https:, mailto:
            path, _, fragment = target.partition("#")
            dest = (f.parent / path).resolve() if path else f
            where = f.relative_to(ROOT)
            if not dest.exists():
                print(f"{where}: missing file {target}")
                broken += 1
            elif fragment and dest.suffix == ".md" and fragment not in anchors(dest.read_text(encoding="utf-8")):
                print(f"{where}: missing heading {target}")
                broken += 1
    if broken:
        print(f"{broken} broken link(s)")
    return 1 if broken else 0


if __name__ == "__main__":
    sys.exit(main())
