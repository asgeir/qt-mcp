#!/usr/bin/env python3
"""Lays out the documentation website for Jekyll (GitHub Pages).

    python3 tools/site.py <out-dir> [--ref <git-ref>] [--baseurl /sonde]

The site has the README (as the home page), the documentation index, the guides,
the walkthroughs, the changelog and an llms.txt for agents; .github/workflows/docs.yml puts the Doxygen
reference under api/. The design documents stay on GitHub, as do source files:
a link to anything not on the site goes to GitHub at --ref. Links between pages
become links to their .html, with their #fragments, which Jekyll's GitHub-style
heading ids keep working. Each page gets front matter, and its text is kept out
of Liquid (QML and JSON have braces). Uses only the standard library.
"""

import argparse
import pathlib
import re
import shutil
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
REPO = "https://github.com/asgeir/sonde"

# Source file -> its path on the site.
PAGES = {
    "README.md": "index.md",
    "docs/README.md": "docs/index.md",
    "CHANGELOG.md": "CHANGELOG.md",
    **{str(p.relative_to(ROOT)): str(p.relative_to(ROOT))
       for p in sorted([*(ROOT / "docs/guide").glob("*.md"), *(ROOT / "docs/examples").glob("*.md")])},
}
# Directories copied as they are (the pages' images).
ASSETS = ["docs/images", "docs/examples/images"]
# Links to these go to the Doxygen reference instead.
API = {"docs/api-reference.md": "api/index.html"}

# The site's menu: (title, path on the site).
NAV = [("Documentation", "docs/index.md"), ("Using Sonde", "docs/guide/using.md"), ("Tools", "docs/guide/tools.md"),
       ("Agent loop", "docs/guide/agent-loop.md"), ("Walkthrough", "docs/examples/invisible-overlay.md"),
       ("Changelog", "CHANGELOG.md")]

LINK = re.compile(r"(\]\()([^)\s]+)(\))")
FENCE = re.compile(r"^(```|~~~)")


def title_of(text, fallback):
    """The page's first level-1 heading, outside code blocks."""
    fenced = False
    for line in text.split("\n"):
        if FENCE.match(line):
            fenced = not fenced
        elif not fenced and line.startswith("# "):
            return line[2:].strip()
    return fallback


def rewrite(target, source, ref):
    """Where a link in source (a path relative to the repository) to target points on the site."""
    if re.match(r"^[a-z]+:", target) or target.startswith("#"):
        return target  # a URL, or a heading on the same page
    path, hash_, fragment = target.partition("#")
    resolved = (ROOT / source).parent.joinpath(path).resolve()
    try:
        repo_path = str(resolved.relative_to(ROOT))
    except ValueError:
        return target
    here = pathlib.PurePosixPath(PAGES[source]).parent
    if repo_path in PAGES:
        page = pathlib.PurePosixPath(PAGES[repo_path]).with_suffix(".html")
        return relative(page, here) + hash_ + fragment
    if repo_path in API:
        return relative(pathlib.PurePosixPath(API[repo_path]), here)
    if any(repo_path == a or repo_path.startswith(a + "/") for a in ASSETS):
        return target
    kind = "tree" if resolved.is_dir() else "blob"
    return f"{REPO}/{kind}/{ref}/{repo_path}" + hash_ + fragment


def relative(page, here):
    """page relative to the directory here, both site paths."""
    up = len(here.parts)
    return "/".join([".."] * up + [str(page)]) if up else str(page)


def convert(source, ref):
    """The site page for the Markdown file source."""
    text = (ROOT / source).read_text(encoding="utf-8")
    out, fenced = [], False
    for line in text.split("\n"):
        if FENCE.match(line):
            fenced = not fenced
        if not fenced:
            line = LINK.sub(lambda m: m.group(1) + rewrite(m.group(2), source, ref) + m.group(3), line)
        out.append(line)
    body = "\n".join(out)
    if "{% endraw %}" in body:
        sys.exit(f"site.py: {source} contains {{% endraw %}}, which would end its raw block")
    title = title_of(text, pathlib.PurePosixPath(source).stem)
    front = f"---\nlayout: default\ntitle: {quote(title)}\n---\n"
    return front + "{% raw %}\n" + body + "\n{% endraw %}\n"


def redirect(page):
    """A page that sends a browser on to page (a site path, relative to where the redirect
    is), with the #fragment it was opened with."""
    target = pathlib.PurePosixPath(page).with_suffix(".html")
    return f"""<!DOCTYPE html>
<meta charset="utf-8">
<title>Moved</title>
<link rel="canonical" href="{target}">
<script>location.replace("{target}" + location.hash);</script>
<meta http-equiv="refresh" content="0; url={target}">
<p>This page has moved to <a href="{target}">{target}</a>.</p>
"""


# llms.txt: the pages an agent should read, as plain Markdown, in order of need:
# (section, [(path, title, what it is for)]).
LLMS = [
    ("For coding agents", [
        ("docs/guide/for-agents.md", "Adding Sonde to an application",
         "the whole job, one page in order"),
        ("templates/agent-instructions.md", "Agent instructions",
         "what to paste into the application's CLAUDE.md or AGENTS.md"),
        ("AGENTS.md", "Working on Sonde", "for an agent changing Sonde itself"),
    ]),
    ("Guides", [
        ("docs/guide/using.md", "Using Sonde in your application",
         "adding it to the build and the code, switching it on, connecting a client"),
        ("docs/guide/tools.md", "The built-in tools",
         "which tool answers which question, object specs, waiting, events, stack samples"),
        ("docs/guide/qml-windows.md", "QML windows and instruments",
         "windows an agent writes in QML, saved templates and trust, Sonde's instruments"),
        ("docs/guide/repro-scripts.md", "Repro scripts", "sonde run: a bug report as a script that checks itself"),
        ("docs/guide/extending.md", "Extending Sonde", "tools, resources and event sources of your own"),
        ("docs/guide/reference.md", "Reference",
         "environment variables, stability, security, troubleshooting, limitations"),
        ("docs/guide/agent-loop.md", "The agent loop",
         "letting an agent build, restart and check the application; IDE templates"),
        ("docs/guide/containers.md", "Containers", "applications in Docker containers"),
        ("docs/guide/release.md", "Release builds", "an MCP interface for users, done safely"),
    ]),
    ("Optional", [
        ("docs/examples/invisible-overlay.md", "The button that stopped working",
         "a walkthrough of the tools on a real bug"),
        ("docs/examples/commit-that-broke.md", "The commit that broke Place order",
         "a repro script, and git bisect run"),
        ("CHANGELOG.md", "Changelog", "what changed in each release"),
        ("docs/guide/feedback.md", "Feedback on Sonde",
         "only when your user asks you for feedback on Sonde"),
    ]),
]


def llms(ref):
    """The site's llms.txt (llmstxt.org): what Sonde is, and links to the Markdown of the pages
    an agent needs, at ref."""
    out = ["# Sonde", "",
           "> An embeddable Model Context Protocol server for Qt 6.8+ applications: linked into a "
           "debug build, it lets an AI agent look inside the running application and drive it "
           "(object trees, properties, input, screenshots, the Qt log, QML windows of its own).",
           ""]
    for section, pages in LLMS:
        out += [f"## {section}", ""]
        for path, title, what in pages:
            if not (ROOT / path).is_file():
                sys.exit(f"site.py: llms.txt names {path}, which doesn't exist")
            out.append(f"- [{title}](https://raw.githubusercontent.com/asgeir/sonde/{ref}/{path}): {what}")
        out.append("")
    return "\n".join(out)


def quote(text):
    """text as a YAML double-quoted string."""
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'


def config(baseurl):
    """The Jekyll configuration."""
    pages = "\n".join(f"  - {path}" for _, path in NAV)
    return f"""title: Sonde
description: An embeddable MCP server for Qt applications, for AI agents to look inside them
baseurl: {quote(baseurl)}
theme: minima
markdown: kramdown
kramdown:
  input: GFM
  hard_wrap: false
header_pages:
{pages}
github_username: asgeir
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("out", type=pathlib.Path)
    parser.add_argument("--ref", default="master", help="the git ref links to GitHub point at")
    parser.add_argument("--baseurl", default="/sonde", help="the site's path on its host")
    args = parser.parse_args()

    out = args.out
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    for source, dest in PAGES.items():
        target = out / dest
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(convert(source, args.ref), encoding="utf-8")
    # The guides were under notes/ until 1.2 (they are under docs/ now): keep old links working.
    for dest in PAGES.values():
        if dest.startswith("docs/"):
            old = out / ("notes/" + dest[len("docs/"):])
            old = old.with_suffix(".html")
            old.parent.mkdir(parents=True, exist_ok=True)
            depth = len(pathlib.PurePosixPath(dest).parent.parts)
            old.write_text(redirect("/".join([".."] * depth + [dest])), encoding="utf-8")
    for asset in ASSETS:
        shutil.copytree(ROOT / asset, out / asset)
    # The menu titles: Jekyll takes them from each page's title, so set them to the short ones.
    for title, path in NAV:
        page = out / path
        page.write_text(re.sub(r"^title: .*$", f"title: {quote(title)}", page.read_text(encoding="utf-8"),
                               count=1, flags=re.M), encoding="utf-8")
    (out / "_config.yml").write_text(config(args.baseurl), encoding="utf-8")
    (out / "llms.txt").write_text(llms(args.ref), encoding="utf-8")
    print(f"site.py: {len(PAGES)} pages in {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
