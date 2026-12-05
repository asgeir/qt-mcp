#!/usr/bin/env python3
"""Checks what the website is made of (designs 0054 and 0056).

    python3 tests/check_site.py               what tools/site.py writes, without Node
    python3 tests/check_site.py --dist DIR    also the built site in DIR (site/dist), after
                                              npm run build, as the docs workflow does

Lays the pages out with tools/site.py in a temporary copy of site/ and checks that:

- llms-full.txt has every part tools/site.py names, in that order, and no relative link
  outside code blocks (an agent that fetched the one file can't resolve one);
- llms.txt names llms-full.txt first;
- every guide, walkthrough, field test and design document is a page, and no link in a page
  points at a .md file of the repository;
- every old .html address has a redirect, and no redirect sits where a page is;
- the home page and the session player's session are there;
- the published API reference gets Doxygen's light and dark switch.

With --dist, the built site has each page as HTML, the theme picker, the search index,
llms.txt, llms-full.txt and the redirects.

Run by tools/check.py with the other documentation checks, and so in CI's lint job.
"""

import argparse
import importlib.util
import pathlib
import re
import shutil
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


def check_layout(layout, problems):
    """What tools/site.py writes, into a temporary copy of site/'s own pages."""
    with tempfile.TemporaryDirectory() as tmp:
        site = pathlib.Path(tmp) / "site"
        shutil.copytree(ROOT / "site", site, ignore=shutil.ignore_patterns("node_modules", "dist", ".astro"))
        result = subprocess.run([sys.executable, str(ROOT / "tools/site.py"), str(site)],
                                capture_output=True, text=True)
        if result.returncode != 0:
            problems.append("tools/site.py failed: " + result.stdout + result.stderr)
            return
        content = site / "src/content/docs"
        public = site / "public"

        full = (public / "llms-full.txt").read_text(encoding="utf-8")
        markers = [m.group(1) for m in re.finditer(r"^<!-- (.*?): ", full, flags=re.M)]
        expected = [title for _, title in layout.FULL]
        if markers != expected:
            problems.append(f"llms-full.txt's parts are {markers}, not {expected}")
        relative = [m.group(1) for m in re.finditer(r"\]\(([^)\s]+)\)", unfenced(full))
                    if not re.match(r"^([a-z]+:|#)", m.group(1))]
        if relative:
            problems.append(f"llms-full.txt has relative links: {relative[:5]}")
        llms = (public / "llms.txt").read_text(encoding="utf-8")
        first = re.search(r"\]\((\S+?)\)", llms)
        if not first or not first.group(1).endswith("/llms-full.txt"):
            problems.append("llms.txt doesn't name llms-full.txt first")

        for folder in ("docs/guide", "docs/examples", "docs/field-tests", "docs/design"):
            for source in sorted((ROOT / folder).glob("*.md")):
                name = "index.md" if source.name == "README.md" else source.name
                page = content / folder / name
                if not page.is_file():
                    problems.append(f"{source.relative_to(ROOT)} is not a page")
                    continue
                links = re.findall(r"\]\(([^)\s#]+\.md)(?:#[^)]*)?\)", unfenced(page.read_text(encoding="utf-8")))
                links = [l for l in links if not re.match(r"^[a-z]+:", l)]
                if links:
                    problems.append(f"{source.relative_to(ROOT)} still links to {links[:3]}")

        for old, _ in layout.redirects("/sonde").items():
            if not (public / old).is_file():
                problems.append(f"no redirect for the old address {old}")
            pages_there = layout.slug(old.replace(".html", ".md"))
            if old.endswith("index.html") and (content / (pages_there + "index.md")).is_file():
                problems.append(f"the redirect {old} would replace a page")
        if not (content / "index.mdx").is_file():
            problems.append("the home page, site/src/content/docs/index.mdx, is missing")
        if not (public / "sessions/invisible-overlay/session.json").is_file():
            problems.append("the home page's session, public/sessions/invisible-overlay, is missing")

    doxyfile = (ROOT / "Doxyfile").read_text(encoding="utf-8")
    if not re.search(r"^HTML_COLORSTYLE\s*=\s*TOGGLE", doxyfile, flags=re.M):
        problems.append("the Doxyfile doesn't give the API reference its light and dark switch")


def check_dist(dist, layout, problems):
    """The site as `npm run build` built it."""
    for page in ["index.html", "docs/index.html", "docs/guide/tools/index.html",
                 "docs/design/index.html", "changelog/index.html",
                 "docs/examples/invisible-overlay/index.html"]:
        if not (dist / page).is_file():
            problems.append(f"the built site has no {page}")
    home = (dist / "index.html").read_text(encoding="utf-8") if (dist / "index.html").is_file() else ""
    if "starlight-theme-select" not in home:
        problems.append("the built pages have no theme picker")
    for name in ["llms.txt", "llms-full.txt", "pagefind/pagefind.js", "sessions/invisible-overlay/session.json"]:
        if not (dist / name).is_file():
            problems.append(f"the built site has no {name}")
    for old in layout.redirects("/sonde"):
        text = (dist / old).read_text(encoding="utf-8") if (dist / old).is_file() else ""
        if "This page has moved" not in text:
            problems.append(f"the built site's {old} is not a redirect")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--dist", type=pathlib.Path, help="the built site, to check too")
    args = parser.parse_args()
    layout = load_site()
    problems = []
    check_layout(layout, problems)
    if args.dist:
        check_dist(args.dist, layout, problems)
    for p in problems:
        print(f"  {p}")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
