#!/usr/bin/env python3
"""Checks what tools/site.py writes for agents and for the design documents (design 0054).

    python3 tests/check_site.py

Lays the site out in a temporary directory and checks that:

- llms-full.txt has every part tools/site.py names, in that order, and no relative link
  outside code blocks (an agent that fetched the one file can't resolve one);
- llms.txt names llms-full.txt first;
- every design document is a page, with the design index as docs/design/index.md, and a
  guide's link to a design stays on the site.

Run by tools/check.py with the other documentation checks, and so in CI's lint job.
"""

import importlib.util
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent


def load_site():
    """tools/site.py as a module, for its lists."""
    spec = importlib.util.spec_from_file_location("site_layout", ROOT / "tools/site.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def unfenced(text):
    """text without its fenced code blocks."""
    out, fenced = [], False
    for line in text.split("\n"):
        if re.match(r"^(```|~~~)", line):
            fenced = not fenced
        elif not fenced:
            out.append(line)
    return "\n".join(out)


def main():
    layout = load_site()
    problems = []
    with tempfile.TemporaryDirectory() as tmp:
        out = pathlib.Path(tmp) / "site"
        result = subprocess.run([sys.executable, str(ROOT / "tools/site.py"), str(out)],
                                capture_output=True, text=True)
        if result.returncode != 0:
            print(result.stdout + result.stderr)
            return 1

        full = (out / "llms-full.txt").read_text(encoding="utf-8")
        markers = [m.group(1) for m in re.finditer(r"^<!-- (.*?): ", full, flags=re.M)]
        expected = [title for _, title in layout.FULL]
        if markers != expected:
            problems.append(f"llms-full.txt's parts are {markers}, not {expected}")
        relative = [m.group(1) for m in re.finditer(r"\]\(([^)\s]+)\)", unfenced(full))
                    if not re.match(r"^([a-z]+:|#)", m.group(1))]
        if relative:
            problems.append(f"llms-full.txt has relative links: {relative[:5]}")

        llms = (out / "llms.txt").read_text(encoding="utf-8")
        first = re.search(r"\]\((\S+?)\)", llms)
        if not first or not first.group(1).endswith("/llms-full.txt"):
            problems.append("llms.txt doesn't name llms-full.txt first")

        designs = sorted(p.name for p in (ROOT / "docs/design").glob("[0-9]*.md"))
        missing = [d for d in designs if not (out / "docs/design" / d).is_file()]
        if missing:
            problems.append(f"design documents not on the site: {missing[:5]}")
        if not (out / "docs/design/index.md").is_file():
            problems.append("the design index is not docs/design/index.md on the site")
        tools = (out / "docs/guide/tools.md").read_text(encoding="utf-8")
        if "github.com/asgeir/sonde/blob/master/docs/design/" in tools:
            problems.append("a guide's link to a design document goes to GitHub, not the site")

    for p in problems:
        print(f"  {p}")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
