# 0054: Every feature in a guide

| | |
|---|---|
| **Status** | Implemented |
| **Implemented in** | "Put every feature in a guide, and the guides in one file for agents" (2026-12-05) |
| **Created** | 2026-12-05 |
| **Updated** | 2026-12-05 |
| **Related** | [0039](0039-testing-the-tool-list.md) (the tool-list test), [0027](0027-tool-names-and-token-cost.md) (tool groups) |

## Summary

Some of what Sonde can do is written down only in the changelog, and some
guide text describes what it did before. This design, for 1.7, makes a
list of every feature grouped by what it is for: a short version at the top
of the README, a full one in a new guide page. It fills the gaps and fixes
the stale text the list shows, and adds a check, run before every push and
in CI, that keeps them filled. For agents, the site gets one Markdown file
with all of it, most important first; for people, the design documents
join the website.

## Motivation

**An inventory** of every feature in the changelog and the implemented
designs (2026-12-05) found about 130. Most are explained in a guide. These
aren't:

- **Missing from every guide** (in the changelog or the design only):
  - using Sonde's helpers in your own tools (`ObjectTree::find`,
    `jsonToVariant`, `Gui::findWindow`, `Gui::grabWindow`, ...), and
    `Sonde::Expected`, the type they return;
  - writing a `GuiIntegration` of your own, and its hooks;
  - `Server::sessions()` and `endSession()` (only in release.md, which is
    about release builds);
  - misuse reported loudly (`qCritical` and an assert off the main thread);
  - `app_info`'s `toolCatalogue` and `sondeVersion`;
  - `sonde --version`, and `sonde NAME` running `sonde-NAME` from `PATH`;
  - on Windows, `sonde start` setting `QT_FORCE_STDERR_LOGGING`;
  - requests before `initialize` on the socket answered with -32002;
  - `SONDE_INSTALL_SHELL_FILES`, and `SONDE_BUILD_CLI` (not in
    developing.md's table either);
  - `llms.txt`, and the website itself (a badge only);
  - smaller ones: a delivery report naming the widget a Qt helper child
    belongs to; `property var` arrays read as values;
    `ToolResult::structuredContent()`.
- **Thin** (a table row, where the feature needs explaining):
  - `object_set`'s value forms (enums by name, geometry, gadgets);
  - the pointer tools' arguments (button, modifiers, double click, drag);
  - `window_resize`;
  - `state_snapshot`'s object limit;
  - `app_status`'s `threadPool`;
  - stack samples on Windows being x64 only;
  - `setSessionApproval`;
  - `sonde session --reset` and `--image`.
- **Stale:**
  - **containers.md** still says the bridge ends when the container
    restarts and the client must reconnect, which 1.6 changed (design
    [0051](0051-a-docker-bridge-that-stays.md)). Its `--timeout` paragraph
    says "give up instead of waiting", not "the first wait only".
  - **tools.md** says scene items other than proxied widgets "aren't
    objects Sonde sees", which 1.6 changed (design
    [0052](0052-objects-that-arent-qobjects.md)). Its contents list leaves
    out the four newest sections.
  - **reference.md** says to click near the left edge of a check box,
    which hasn't been needed since 1.4.
  - **The README's `event` row** lists the event sources without `focus`
    and `handover`.

**Why it happens.** The rule "say what changed" names the changelog and
"the guides the change touches". A change adds its changelog entry, which
is checked by review only. Nothing says which guide a feature belongs in,
and nothing notices when a guide goes stale.

**The README** is 229 lines. Its "Built-in tools" table, with a
"What they do" column of up to 60 words a row, is a third of it. A reader
learns what Sonde does from "Why" and the table, and not at all about
repro scripts, taking turns, containers or extending it, unless they read
the documentation list at the end.

**Agents fetch one page.** An agent that reads documentation from the web
usually gets one page per request, and many fetch tools cut a long page
short or summarise it. `llms.txt` is a list of links: useful to an agent
that will make ten more requests, not to one that makes one.

**The design documents aren't on the website.** A guide's link to a
design goes to GitHub, a different site with a different look, and there
is no browsing them on the site. They are where "why is it like this?" is
answered, and people do browse them.

**Goals:**
- Every feature in at least one guide, where a reader would look for it.
- The README says what Sonde can do, grouped, in a page's length.
- A check catches the mechanical part: a public header, a `sonde`
  command, an environment variable or a CMake option that no guide names.

**Non-goals:**
- The website's design (Starlight, search; a design of its own, next).
- Rewriting the guides. Gaps are filled where they belong.
- The design documents in the agent's file: they are history, and an
  agent reading them learns what was decided against as much as what is.

## Design

### The feature list

A new guide page, **docs/guide/features.md**, lists every feature, grouped
by what it is for:

- Seeing the application
- Driving it
- Watching it over time
- QML and windows of the agent's own
- Taking turns with the user
- Repro scripts
- Running and connecting
- Security and sessions
- Extending it
- Building and packaging

Each feature is one line, linked to the guide section that explains it:

```markdown
- **Where focus really is:** through a scene's focus item and a proxied
  widget, with each change as an event ([tools](tools.md#where-is-focus))
```

The README gets a **"Features"** section after "Why": the same groups,
two to four lines each, ending with a link to features.md. It replaces the
"What they do" column of "Built-in tools". That section keeps one line per
group naming its tools, which the tool-list test checks, and links to
tools.md for what each does.

### Filling the gaps

Each missing or thin feature above goes into the guide it belongs in. The
largest is a new section in extending.md, **"Using Sonde's helpers, and
toolkits of your own"**: `Expected` and errors, the `ObjectTree` and `Gui`
helpers in a tool of your own, and a `GuiIntegration` subclass with its
hooks (`notHandled()` to let the next one answer). The stale text is
corrected. A changelog entry is not coverage.

### The check

A new script, `tests/check_coverage.py`, run by `tools/check.py` with the
link check and in CI's lint job. It fails, naming each one, when any of
these appears in no user guide:

- a public header (`src/*/sonde/*.h`);
- a `sonde` command, from the command table in `tools/cli/`;
- an environment variable the libraries or tools read (`qEnvironmentVariable`
  and `getenv` with a `SONDE_` name);
- a CMake option (`option(SONDE_...)`).

"User guides" are README.md, docs/guide/ except architecture.md,
developing.md and reviewing.md, and the walkthroughs. A name that is
deliberately undocumented (an internal test switch) goes in a short list
in the script, with the reason beside it.

It also checks that each entry under the changelog's "Unreleased" →
"Added" links to a guide (`docs/guide/` or a walkthrough), so a new
feature can't land with only its changelog entry. Tools are checked as
now, by `test_catalogue.cpp`.

### Where the rule is written

AGENTS.md's "Say what changed" and reviewing.md's checklist say that a new
feature gets a line in features.md and is explained in the guide that
line links to, and that its changelog entry links there.

### One file for agents: `llms-full.txt`

`tools/site.py` writes **llms-full.txt** next to `llms.txt` (the name
[llmstxt.org](https://llmstxt.org) gives a site's whole documentation in
one file): the user guides' Markdown, joined, in order of what an agent
most often needs, so a file cut short still has what matters:

1. What Sonde is, and a contents list of the file, with each part's own
   URL, so an agent whose copy was cut short knows what it missed and
   where to fetch it.
2. Adding Sonde to an application (for-agents.md), then the agent
   instructions template.
3. Using the tools (tools.md), then the feature list (features.md).
4. Troubleshooting and limitations (from reference.md), then the rest of
   reference.md.
5. QML windows, repro scripts, extending, the agent loop, containers,
   release builds, feedback.

Walkthroughs, the changelog, the developer guides and the design documents
are left out; the contents list links to them. Each part starts with a
heading naming its page, and links between pages become links within the
file; links to anything else become absolute. At about 200 KB, the whole
of it is bigger than some tools take, which is why the order matters.

`llms.txt` names it first, and the README's note for coding agents and
for-agents.md link to it.

### The design documents on the website

`tools/site.py` puts docs/design/ on the site, at design/, with its
README as the index, so a guide's link to a design stays on the site. The
documentation index links to it. Design documents link to source files and
commits on GitHub, as the guides do.

### Tests

- The check passes on the finished branch, and fails, naming it, when a
  header, a command, an environment variable or an option is taken out of
  the guides, and when an "Added" entry has no guide link.
- The link check covers features.md's links, as it covers every guide's.
- `tools/site.py` fails when a page llms-full.txt names doesn't exist, as
  it does for llms.txt; the site build in CI runs it. A test reads the
  file it writes: every part is there, in order, and no link in it is
  relative.

## Decisions as proposed

1. **Where the full list lives.** Settled; see below.
2. **The README's tool table.** Settled; see below.
3. **The check.** Settled; see below.
4. **New features.** Settled; see below.
5. **How much of the gap list to fill in 1.7.** Settled; see below.
6. **One file for agents.** Settled; see below.
7. **The design documents on the website.** Settled; see below.

The options, with the recommendation first:

1. **Where the full list lives:** a guide page of its own,
   features.md, with a short version in the README. *Alternatives:* the
   whole list in the README (about 130 lines, doubling it); or only the
   README's short list, the guides' contents being the rest (no one place
   says everything Sonde does).
2. **The README's tool table:** keep one line per group naming its tools,
   and drop the "What they do" column, which the Features section and
   tools.md replace. *Alternatives:* drop the table, tools.md having the
   names (the README no longer shows the tool names at a glance, and the
   tool-list test checks tools.md only); or keep it as it is (a third of
   the README, saying again what Features says).
3. **The check:** a Python script beside the link check, run before every
   push and in CI's lint job. *Alternative:* in `test_catalogue.cpp`, as
   first planned (it already checks the tool tables; but headers, commands,
   variables and options are in source files, not in the running server,
   and a C++ test would need the source tree's paths built in).
4. **New features:** the check also requires an "Added" entry to link to a
   guide. *Alternative:* the rule in AGENTS.md and reviewing.md only
   (review has missed it before: that is how the gaps above came about).
5. **How much of the gap list to fill in 1.7:** all of it, missing and
   thin. *Alternative:* only the missing (the thin ones are named in a
   table, which is how they went unexplained).
6. **One file for agents:** `llms-full.txt`, the user guides joined in
   order of need, with a contents list first, in 1.7. *Alternatives:* one
   file per kind of agent (adding Sonde; using the tools: the agent has to
   know which it needs, and most need a bit of both); or a summary written
   for agents (a second copy of the guides that drifts from them, which
   is what this design is fixing); or waiting for the website design
   (Starlight would change how the site is built, but not this file, which
   is made from the Markdown).
7. **The design documents on the website:** yes, at design/, in 1.7, and
   not in llms-full.txt. *Alternatives:* also in llms-full.txt, at the end
   (600 KB more, past where most tools stop reading); or with the website
   design (people have wanted them on the site already; it is a few lines
   of `tools/site.py`, and Starlight would keep them).

## Decisions

All seven settled as recommended (2026-12-05).

1. **Where the full list lives:** a guide page, features.md, with a short
   version in the README.
2. **The README's tool table:** one line per group naming its tools; the
   "What they do" column goes.
3. **The check:** a Python script beside the link check, run before every
   push and in CI's lint job.
4. **New features:** the check requires an "Added" entry to link to a
   guide.
5. **How much of the gap list to fill in 1.7:** all of it, missing and
   thin.
6. **One file for agents:** `llms-full.txt`, the user guides joined in
   order of need, with a contents list first, in 1.7.
7. **The design documents on the website:** at design/, in 1.7, and not
   in llms-full.txt.

## Implementation notes

Implemented in "Put every feature in a guide, and the guides in one file
for agents" (2026-12-05).

- **features.md doesn't count as coverage.** A name listed only there would
  pass the check without being explained, so the check reads every user
  guide except features.md. Found by taking `sonde status` out of
  agent-loop.md: the check still passed, because features.md named it.
- **Contributor options** (`SONDE_COVERAGE`, `SONDE_BUILD_TESTS`, ...) are
  exempt, with the reason in the script: developing.md explains them, and
  they mean nothing to someone using Sonde.
- **Flags in `object_set`** are one string, `"AlignLeft|AlignTop"`, not a
  list: found while writing the new "Driving the application" section,
  against `jsonToVariant()`.
- **using.md in llms-full.txt.** The order above left it out; it comes
  first in the last group, after the reference, since for-agents.md
  already covers adding Sonde.
- **Links in llms-full.txt** to a page in the file become `#fragment` (or
  `#page`): the file is read as text, where a heading named in a link is
  enough to find. Links to other site pages become the site's URLs; to
  source files, GitHub's.
- **The site check** is `tests/check_site.py`, run with the coverage check
  in the "every feature in a guide" step. `docs.yml` now also rebuilds the
  site when `templates/` changes, since the agent instructions template is
  in llms-full.txt.
- **Size:** llms-full.txt is about 227 KB.

## Alternatives considered

- **Generating features.md from the changelog.** Changelog entries say
  what changed, not what exists: a feature changed three times has three
  entries, and none says how to use it now.
- **Checking every public function, not only headers.** Doxygen already
  checks that each is documented in the API reference; a guide explains
  what to use them for, which a name check can't tell.

## References

- The feature inventory (2026-12-05), made from CHANGELOG.md and the
  design index against the guides.
