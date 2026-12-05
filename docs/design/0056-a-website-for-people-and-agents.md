# 0056: A website for people and agents

| | |
|---|---|
| **Status** | Implemented |
| **Implemented in** | "Rebuild the website with Starlight, search and a session player" (2026-12-05) |
| **Created** | 2026-12-05 |
| **Updated** | 2026-12-05 |
| **Related** | [0054](0054-every-feature-in-a-guide.md) (the feature list, llms-full.txt, the design documents on the site) |

## Summary

The website is the repository's Markdown, laid out for Jekyll: the README
as the home page, a menu of six pages, no search, and nothing that moves.
This design rebuilds it with Astro Starlight: a home page that pitches
rather than lists, a sidebar that reaches every guide, search, and a
session player that replays a real agent session, tool call by tool call,
with its screenshots. The guides stay plain Markdown in `docs/`, readable
on GitHub and in `llms-full.txt`. The walkthrough whose output looks
spliced is run again, as one session, and the player is fed from that run.

## Motivation

**What the usability review found** (a fresh agent, 2026-12-04), and what
is still open after 1.5 and 1.7:

- **The home page is the README:** the tool table, the environment, the
  security section, the contributor section. "A newcomer gets everything at
  once." The Wireshark field test, the best evidence that Sonde works on a
  large real application, is a link deep in the docs index.
- **The menu reaches six pages,** and nothing else without the docs index:
  not For agents, Containers, Release builds, Reference or the API. There
  is no search.
- **The docs landing page is a repository README:** "This directory
  holds...", a file tree, contributor rules, links named by file.
- **The invisible-overlay walkthrough looks spliced:** ragged columns, a
  screenshot stamped six hours after the events, and the main window under
  two ids in one session. Its claim, "all outputs below are real", invites
  the check. The two ids aren't splicing: Sonde's window lines give the
  `QWindow`'s id with the widget's class (`@0x8f6e... QMainWindow "Acme
  Orders"`), while the tree shows the `QMainWindow` itself (`@0x16f3...
  QMainWindow#orderWindow`). The same window, two ids.
- **Repetition:** the same environment table, connect commands and
  debug-only advice on the home page, using.md, for-agents.md and
  agent-loop.md, which have drifted apart before.

**What the user asked for** (2026-12-04): search, and interactive
components for demonstrations.

**Goals:**
- A home page that says what Sonde is and shows it working, in a screen or
  two, and sends each reader to their next page.
- Every page reachable from the sidebar; search over all of it.
- One demonstration that moves: a real session, replayed.
- Light or dark, as the reader chooses (added at the user's request,
  2026-12-05).
- The guides stay plain Markdown, one source for GitHub, the site and
  `llms-full.txt`.
- What works now keeps working: `llms.txt`, `llms-full.txt`, the API
  reference under `api/`, the design documents, the link and coverage
  checks, and old links.

**Non-goals:**
- Rewriting the guides (0054 filled their gaps), or a new visual identity.
- Documentation for each version: the site shows the latest release, as
  now; `llms.txt` links are pinned to it.
- A live application in the browser.

## Design

### Starlight

The site is built with [Astro Starlight](https://starlight.astro.build),
a documentation theme for Astro: a sidebar, a contents list per page, light
and dark, search with [Pagefind](https://pagefind.app) (an index built
with the site, searched in the browser, no service), and MDX for pages with
components. A `site/` folder holds the Astro project: its configuration,
the home page, the player and the demo pages. Node and the packages are
needed only to build the site, in its CI job and on a machine that
previews it; the library and its build don't change.

### Light or dark

Every page can be read light or dark. Starlight's theme picker, in the
header, offers light, dark, or the system's setting, which is the default;
the choice is remembered in the browser. The parts written for the site
use Starlight's colours, so they follow it: the home page, and the session
player's conversation and controls (the screenshots are the application's,
as it was). The API reference, which Doxygen writes, gets Doxygen's own
switch (`HTML_COLORSTYLE = TOGGLE` for the published reference), and starts
from the system's setting too. The logo draws its own sky and sea, so it
reads on either.

### The guides stay Markdown

`tools/site.py` copies the Markdown into Starlight's content folder, as it
lays it out for Jekyll now: each page gets front matter (its title, its
sidebar place), and links between pages are rewritten to the site's paths;
links to source files go to GitHub at the release's tag. The files in
`docs/` stay as they are, so GitHub, the link check, the coverage check and
`llms-full.txt` read the same text. Only the home page and the demo pages
are written for the site, as MDX, in `site/`.

### The home page

A page of its own, not the README:

1. What Sonde is, in two sentences, and the picture.
2. The session player, on the invisible-overlay session: Sonde working,
   before anything is explained.
3. Why: the README's six points, short.
4. A quick start: ten lines of CMake and C++, and the next step.
5. Where to go next, by reader: "add it to an application" (using), "I am
   an agent" (for-agents, `llms-full.txt`), "what can it do" (features),
   "is it safe" (security), "does it work on a real application" (the
   Wireshark field test).

The README stays the repository's front page, for GitHub.

### The sidebar

| Group | Pages |
|---|---|
| Start | What Sonde is, Features, Using Sonde, For agents |
| Guides | The tools, QML windows, Repro scripts, The agent loop, Containers, Release builds, Extending, Feedback |
| Walkthroughs | the four walkthroughs, the field tests |
| Reference | Reference, API reference (Doxygen, under `api/`), Changelog |
| Design | the design index, and the documents by number |
| Working on Sonde | How it works, Developing, Reviewing |

The docs landing page, `docs/README.md`, becomes the site's "Start" page
without its repository parts (the file tree and the contributor rules move
to CONTRIBUTING.md, where contributors look), and its links use titles.

### The session player

A component that replays a session: on the left the conversation, the
agent's words and each tool call with its reply, one step at a time; on
the right the application's window, as the latest screenshot showed it.
Play, pause, step, and a link to each step, so a guide can point at one
moment.

**What it plays** is a trace: the session's tool calls and their replies,
with the images, as JSON, and captions for the agent's words.

**Where traces come from:** the server writes one when asked,
`SONDE_TRACE=path` in a debug build, one JSON line per request and reply,
images saved beside it. It records what the server received and answered,
whatever the client and transport, so a walkthrough's output and the
player's come from the same run. The captions are written by hand, from the
agent's own words in that run, as the walkthroughs' prose is now.

### The walkthrough, run again

invisible-overlay is run again as one session, traced: the walkthrough's
output is copied from the trace, and the player plays it. Before that, the
window lines give the id of the object the tree shows for a window, so one
window has one id in a session: `describeWindow()` gives
`@0x16f3... QMainWindow "Acme Orders"`, the `QMainWindow`'s id, which every
tool already takes.

### What keeps working

- **`llms.txt` and `llms-full.txt`**, written by `tools/site.py` as now,
  into the site's root.
- **The API reference,** built by Doxygen and put under `api/`, as now.
- **The checks:** `tests/check_links.py` and `tests/check_coverage.py`
  read `docs/` as now; `tests/check_site.py` checks the Starlight build's
  output, `llms-full.txt` and the design pages. The site's CI job builds it
  on every push that changes the docs, as a check, and deploys on a
  release.
- **Old links:** the Jekyll site's pages end in `.html`
  (`docs/guide/tools.html`), Starlight's in `/` (`docs/guide/tools/`). Each
  old page gets a redirect, as the `notes/` pages did in 1.2.
- **Packages** are pinned in `site/package-lock.json` and updated by
  Dependabot, like the Actions.

### Guides

- developing.md: building and previewing the site (`npm ci`, `npm run
  dev`), and where its parts are.
- reference.md: `SONDE_TRACE`.
- The changelog.

### Tests

- `tests/check_site.py`: the Starlight build has every guide, walkthrough
  and design document; the home page and the player's page; `llms.txt`,
  `llms-full.txt` and a redirect for each old `.html` page; no link to a
  `.md` file left in a page.
- A unit test: with `SONDE_TRACE`, a session's requests and replies are
  written in order, with their images; without it, nothing is.
- `describeWindow()` gives the tree's object's id, and every tool that
  takes a window spec finds the window by it.
- `tests/check_site.py`: the theme picker is on the pages, and the
  published API reference has Doxygen's light and dark switch.

## Implementation notes

- **The session is a person's, not an agent's.** The invisible-overlay
  walkthrough is run by hand with the `sonde` command, and that is what was
  traced and is replayed; the home page says so, and that an agent makes the
  same calls. The captions are the walkthrough's own words, shortened, in
  `site/sessions/invisible-overlay.captions.json`.
- **Ids repeat in a trace.** The `sonde` command starts each call at
  request id 1, so `tools/session.py` pairs each reply with the latest
  request before it with the same session and id.
- **Paths are scrubbed.** Log events carry the source file's absolute path,
  so the converter replaces a given prefix with `...`; the published session
  holds no home folder.
- **Redirects can't sit on pages.** `docs/index.html` and
  `docs/design/index.html`, the Jekyll site's indexes, are still the
  addresses of the new indexes, so they get no redirect; a redirect there had
  replaced the page in the first build.
- **The player's styles are global** (with a `sonde-player` prefix): Astro
  scopes a component's styles to its template, and the player builds its
  steps in the browser.
- **The screenshots are unchanged.** Run again offscreen, the three
  walkthrough images came out byte for byte the same, so git shows only the
  text.
- **No test that nothing is traced without `SONDE_TRACE`.** With the
  variable unset there is no trace object, and nothing outside the server
  could tell; a test that looked for a file nothing would write proved
  nothing, and was dropped.
- **Telemetry is off.** Astro collects anonymous usage data unless told not
  to; the site's scripts and the workflow set `ASTRO_TELEMETRY_DISABLED`.
  The very first build, before that was set, may have sent one event.
- **The packages:** astro 7.4 and @astrojs/starlight 0.43, with Pagefind
  1.6; 266 packages, pinned in `site/package-lock.json`, updated monthly by
  Dependabot.

## Decisions as proposed

1. **The site's builder.** Settled; see below.
2. **Where the pages come from.** Settled; see below.
3. **The home page.** Settled; see below.
4. **The session player's traces.** Settled; see below.
5. **One window, one id.** Settled; see below.
6. **Old links.** Settled; see below.

The options, with the recommendation first:

1. **The site's builder:** Astro Starlight, with Pagefind search and MDX
   for components. *Alternatives:* Jekyll as now, with Pagefind added and
   the sidebar and player built by hand (search is possible, but navigation,
   a contents list, dark mode and components would all be ours to make and
   keep); Docusaurus (React, heavier, and its search wants Algolia or a
   plugin); MkDocs Material (Python, good search, but components mean
   writing raw HTML and JavaScript).
2. **Where the pages come from:** the guides stay plain Markdown in
   `docs/`, laid out for Starlight by `tools/site.py`; only the home page
   and demos are MDX, in `site/`. *Alternative:* move the guides into the
   Astro project as MDX (components anywhere, but GitHub shows MDX poorly,
   `llms-full.txt` would read MDX, and the checks would need to learn it).
3. **The home page:** a page of its own, a pitch with the player. The
   README stays the repository's front page. *Alternative:* trim the README
   and keep it as the home page (one page for two readers: GitHub visitors
   want build badges and the quick start; the site's want the pitch).
4. **The session player's traces:** written by the server with
   `SONDE_TRACE`, captions by hand. *Alternatives:* `sonde-bridge --trace`
   (no library change, but misses clients on HTTP); traces assembled from a
   walkthrough's Markdown (no new code, but not real: the player would show
   what someone pasted); or recorded screen video (doesn't show the tool
   calls, which is the point).
5. **One window, one id:** window lines give the id of the object the tree
   shows for the window. *Alternative:* keep the `QWindow`'s id and say in
   the walkthrough that a window has two (true, but every reader who
   compares them would stumble, as the reviewer did).
6. **Old links:** a redirect page for each old `.html` page. *Alternative:*
   let them break (links in issues, chats and agents' memories would 404).

## Decisions

All six settled as recommended (2026-12-05). With them, the user asked that
readers can choose light or dark; see "Light or dark".

1. **The site's builder:** Astro Starlight, with Pagefind search and MDX.
2. **Where the pages come from:** the guides stay plain Markdown in
   `docs/`; the home page and demos are MDX, in `site/`.
3. **The home page:** a page of its own, a pitch with the player; the
   README stays the repository's front page.
4. **The session player's traces:** written by the server with
   `SONDE_TRACE`; captions by hand.
5. **One window, one id:** window lines give the id of the object the tree
   shows for the window.
6. **Old links:** a redirect page for each old `.html` page.

## Alternatives considered

- **Keep Jekyll, and fix only the review's points.** The home page, the
  menu and the walkthrough can be fixed in Jekyll; search and a player
  could be added by hand. Starlight gives the navigation, search and
  components that the user asked for, maintained by others.
- **A hosted search service (Algolia).** An account, a crawler and a
  service to depend on, for a site Pagefind indexes at build time.

## References

- The usability review of the website (2026-12-04): "Top 10 changes",
  items 6 to 8, and "Finding things".
- The discussion that led to it (2026-12-04): Docusaurus raised, for
  "search, and the possibility of interactive components for
  demonstrations".
