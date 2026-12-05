# Sonde documentation

This directory holds the project's documentation. Start here to find the right
document for what you are trying to do.

Sonde is a C++ library that you add to a Qt application so that an AI agent
(or any other [Model Context Protocol](https://modelcontextprotocol.io) client)
can look inside the running application: take screenshots, click buttons, type
text, inspect objects and read the application's log. It is meant as a
**debugging aid**: the built-in tools must not ship in a release build. An
application can still offer its own, deliberately limited MCP API in a
release; [guide/release.md](guide/release.md) explains how.

## Which document do I need?

| I want to...                                               | Read |
|------------------------------------------------------------|------|
| See everything Sonde can do                                | [guide/features.md](guide/features.md): every feature, grouped, with where it is explained |
| Add Sonde to my application and connect a client to it     | [guide/using.md](guide/using.md) |
| Have a coding agent add Sonde to my application (the page to give it) | [guide/for-agents.md](guide/for-agents.md) |
| Find the right tool for a question ("what is in this table?", "did it finish?") | [guide/tools.md, "Which tool answers my question?"](guide/tools.md#which-tool-answers-my-question) |
| Let an agent open windows of its own in the application, or use Sonde's instruments | [guide/qml-windows.md](guide/qml-windows.md) |
| Turn a bug report into a script that checks itself (`sonde run`) | [guide/repro-scripts.md](guide/repro-scripts.md) |
| Add tools, resources or event sources of my own | [guide/extending.md](guide/extending.md) |
| Look up an environment variable, what stays stable, security, or what to do when it doesn't work | [guide/reference.md](guide/reference.md) |
| Let an agent build, restart and check my application itself (VS Code, CLion templates) | [guide/agent-loop.md](guide/agent-loop.md) |
| Use it with an application running in a Docker container   | [guide/containers.md](guide/containers.md) |
| Have an agent reproduce, minimise and try to fix bug tickets on its own | [guide/ticket-triage.md](guide/ticket-triage.md), with the code in [examples/ticket-triage/](../examples/ticket-triage/) |
| Offer an MCP interface in a release build, safely           | [guide/release.md](guide/release.md) |
| Let testers record bugs as repro scripts in a QA build      | [guide/release.md, "Recording bugs in QA builds"](guide/release.md#recording-bugs-in-qa-builds) |
| Understand how the library works inside                    | [guide/architecture.md](guide/architecture.md) |
| Build the library, run the tests, fix a bug or add a feature | [guide/developing.md](guide/developing.md) |
| Review a change to the library                             | [guide/reviewing.md](guide/reviewing.md) |
| Have my agent write feedback on Sonde after using it       | [guide/feedback.md](guide/feedback.md) |
| Find out *why* something is designed the way it is, or propose a change | [design/README.md](design/README.md): numbered design documents, RFC style, also on the website |
| See what Sonde can do, on a real bug, step by step         | [examples/invisible-overlay.md](examples/invisible-overlay.md) |
| See an agent visualise live data in its own QML window to find a timing bug | [examples/packet-lag.md](examples/packet-lag.md) |
| See an agent port a Qt Widgets window to QML, against the running application | [examples/widgets-to-qml.md](examples/widgets-to-qml.md) |
| Turn a bug report into a script that checks itself, and find the commit that broke it | [examples/commit-that-broke.md](examples/commit-that-broke.md) |
| See how Sonde did in a field test on a large real application (Wireshark) | [field-tests/wireshark.md](field-tests/wireshark.md) |
| See how well agents find and use Sonde's tools, and why the list is short | [field-tests/tool-list.md](field-tests/tool-list.md) |
| Find an example application to try or copy from            | [../examples/README.md](../examples/README.md): every example, what it shows, and how to run it |
| Get a one-page overview                                    | [../README.md](../README.md) (the repository README) |
| Look up a class or function                                | [api-reference.md](api-reference.md), then the [API reference](https://asgeir.github.io/sonde/api/) for the latest release, or generate it: `cmake --build build --target docs` and open `build/docs/html/index.html` |

### Suggested reading order by role

- **New to Sonde, or deciding whether to use it:** the walkthrough
  [examples/invisible-overlay.md](examples/invisible-overlay.md). It shows
  the tools solving a real bug, with real output.
- **Library user (application developer):** [using.md](guide/using.md), then
  [tools.md](guide/tools.md), then [agent-loop.md](guide/agent-loop.md) to
  let your coding agent run and check the application itself. Read
  [Security](guide/reference.md#security) before enabling the server
  anywhere other than your own machine, and [release.md](guide/release.md) before shipping any MCP
  interface to users.
- **Contributor (bug fixes, features):** [architecture.md](guide/architecture.md),
  then [developing.md](guide/developing.md). Skim [reviewing.md](guide/reviewing.md)
  so you know what reviewers will check.
- **Reviewer:** [reviewing.md](guide/reviewing.md), with
  [architecture.md](guide/architecture.md) open for reference.
- **AI agent working on the code:** [AGENTS.md](../AGENTS.md), then
  [architecture.md](guide/architecture.md); it has a file-by-file map and the
  rules the code relies on. Then
  [developing.md](guide/developing.md) for the commands that build and verify
  your changes. The doc comments in the headers under `src/*/sonde/` are the
  detailed reference.
- **AI agent using a running application through Sonde:** the server sends
  usage instructions in its `initialize` response, and every tool describes
  itself. [tools.md](guide/tools.md)
  explains the same material for humans.

## Contents

```
docs/
├── README.md              this index
├── api-reference.md       map of the public API; front page of the Doxygen reference
├── guide/
│   ├── using.md           adding Sonde to an application and connecting a client
│   ├── for-agents.md      the same, condensed for a coding agent
│   ├── tools.md           the built-in tools: which answers which question, object specs, events
│   ├── qml-windows.md     windows an agent writes in QML, templates, Sonde's instruments
│   ├── repro-scripts.md   sonde run: bug reports as scripts that check themselves
│   ├── extending.md       tools, resources and event sources of your own
│   ├── reference.md       environment variables, stability, security, troubleshooting, limitations
│   ├── architecture.md    how the library is put together
│   ├── developing.md      building, testing, adding a tool, making a release
│   ├── reviewing.md       how to review changes
│   ├── agent-loop.md      letting an agent build, run and restart the application; IDE templates
│   ├── containers.md      applications in Docker containers, launched from an IDE
│   ├── ticket-triage.md   an agent that triages bug tickets, in a disposable container
│   ├── release.md         an MCP interface in a release build: what to do and not do
│   ├── feedback.md        questions an agent answers when its user asks for feedback on Sonde
│   └── images/            screenshots used by the guides
├── field-tests/
│   └── wireshark.md       a field test: agents fixing bugs in Wireshark, with and without Sonde
├── design/                numbered design documents (RFC style): why things are the way they are
│   ├── README.md          the roster, with status
│   ├── 0001-design-documents.md   how design documents work
│   └── 0002-...md onwards         one per design
└── examples/
    ├── invisible-overlay.md   walkthrough: diagnosing a button that stopped working
    ├── packet-lag.md          walkthrough: a network timing bug, found with an agent-made QML window
    ├── widgets-to-qml.md      walkthrough: a widgets window ported to QML while it runs, and saved as a template
    ├── commit-that-broke.md   walkthrough: a repro script, and git bisect run finding the commit that broke it
    └── images/                screenshots used by the walkthroughs
```

## Keeping the documentation up to date

- When you change behaviour that a guide describes, update the guide in the
  same change. Reviewers check for this (see [reviewing.md](guide/reviewing.md)).
- When you add a document under `docs/`, add it to the table and the contents
  tree above.
- **Design changes get a design document** in `design/`, numbered and never
  deleted. Implementing one updates its status and its "Implementation
  notes" (what changed along the way), not its design. See
  [design/0001](design/0001-design-documents.md).
- Walkthroughs in `examples/` show real output. Re-run them when the tools'
  output changes, and keep their example applications in `examples/` working.
- Write for a junior developer. Explain project-specific terms the first time
  you use them, and prefer concrete examples and exact commands over general
  statements.
- Document classes and functions in the source code with Doxygen comments; the
  `docs` build target fails if anything is undocumented. The guides here
  explain *how to use* and *why*, not every parameter.
