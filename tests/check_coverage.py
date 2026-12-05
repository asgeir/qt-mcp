#!/usr/bin/env python3
"""Checks that every feature a name can stand for is in a user guide (design 0054).

    python3 tests/check_coverage.py

Fails, naming each, when one of these appears in no user guide:

- a public header (src/*/sonde/*.h);
- a `sonde` command, from the command table in tools/cli/commands.cpp;
- an environment variable the libraries or tools read (a "SONDE_..." string in their source);
- a CMake option (option(SONDE_...) in CMakeLists.txt).

And when an entry under the changelog's "Unreleased" -> "Added" has no link to a guide
(docs/guide/ or a walkthrough in docs/examples/): a changelog entry says what changed, a
guide says how to use it.

User guides are README.md, docs/guide/ (except the ones for working on Sonde itself, and
features.md, which only lists) and the walkthroughs. Tools are checked by tests/gui/test_catalogue.cpp. Run by
tools/check.py with the link check, and so in CI's lint job.
"""

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent

# Guides for working on Sonde itself, not for using it; and the feature list, which links
# to where each feature is explained but explains none.
NOT_USER_GUIDES = {"architecture.md", "developing.md", "reviewing.md", "features.md"}

# Names left out of the user guides on purpose, with the reason.
EXEMPT = {
    # CMake options for working on Sonde, explained in developing.md.
    "SONDE_COVERAGE": "a contributor's option (developing.md)",
    "SONDE_BUILD_CHAOS": "a contributor's option (developing.md)",
    "SONDE_BUILD_FUZZERS": "a contributor's option (developing.md)",
    "SONDE_CLANG_TIDY_CACHE": "a contributor's option (developing.md)",
    "SONDE_STRICT_WARNINGS": "a contributor's option (developing.md)",
    "SONDE_BUILD_TESTS": "a contributor's option (developing.md)",
    "SONDE_BUILD_EXAMPLES": "a contributor's option (developing.md)",
}


def user_guides():
    """The text of every user guide, joined."""
    files = [ROOT / "README.md"]
    files += [p for p in sorted((ROOT / "docs/guide").glob("*.md")) if p.name not in NOT_USER_GUIDES]
    files += sorted((ROOT / "docs/examples").glob("*.md"))
    return "\n".join(p.read_text(encoding="utf-8") for p in files)


def headers():
    """Public header names: "server.h"."""
    return sorted({p.name for p in ROOT.glob("src/*/sonde/*.h")})


def commands():
    """The sonde command's commands, from its table: "start", "--version"."""
    text = (ROOT / "tools/cli/commands.cpp").read_text(encoding="utf-8")
    return re.findall(r'add\(\{ QStringLiteral\("([a-z-]+)"', text)


def environment_variables():
    """SONDE_ names quoted in the libraries' and tools' source."""
    names = set()
    for folder in ("src", "tools"):
        for p in (ROOT / folder).rglob("*"):
            if p.suffix in (".cpp", ".h"):
                names.update(re.findall(r'"(SONDE_[A-Z0-9_]+)"', p.read_text(encoding="utf-8")))
    return sorted(names)


def cmake_options():
    """The top-level CMakeLists.txt's options."""
    text = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    return re.findall(r"option\((SONDE_[A-Z0-9_]+)", text)


def added_entries():
    """The top-level entries under "Unreleased" -> "Added" in the changelog."""
    text = (ROOT / "CHANGELOG.md").read_text(encoding="utf-8")
    m = re.search(r"^## Unreleased\n(.*?)(?=^## )", text, flags=re.S | re.M)
    if not m:
        return []
    added = re.search(r"^### Added\n(.*?)(?=^### |\Z)", m.group(1), flags=re.S | re.M)
    if not added:
        return []
    return [e.strip() for e in re.split(r"^- ", added.group(1), flags=re.M)[1:]]


def main():
    guides = user_guides()
    missing = []

    def need(kind, name, pattern):
        if name not in EXEMPT and not re.search(pattern, guides):
            missing.append(f"{kind} {name}")

    for h in headers():
        need("header", h, re.escape(h))
    for c in commands():
        need("command", f"sonde {c}", r"sonde " + re.escape(c) + r"(?![\w-])")
    for v in environment_variables():
        need("environment variable", v, re.escape(v) + r"(?![A-Z0-9_])")
    for o in cmake_options():
        need("CMake option", o, re.escape(o) + r"(?![A-Z0-9_])")
    for entry in added_entries():
        if not re.search(r"\]\((?:\.\./)*docs/(?:guide|examples)/", entry):
            missing.append("changelog entry without a guide link: " + entry.split("\n")[0][:70])

    for m in missing:
        print(f"  not in a user guide: {m}")
    if missing:
        print(f"{len(missing)} feature(s) not in a guide (design 0054): explain each in the guide "
              "it belongs in, and give it a line in docs/guide/features.md")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
