# Security

Sonde lets a program outside your application look inside it and drive it.
Some of that is its purpose, and some of it must be impossible. This page
says which is which, and how to report a problem.

## Reporting a vulnerability

Please report it privately, through GitHub: on the repository's **Security**
tab, choose **Report a vulnerability**. Don't open a public issue for it.

Say what you found, how to reproduce it (a small program or a sequence of
MCP messages is ideal), which version of Sonde and Qt, and on which
platform. You'll get an answer once the report has been read, and the fix
will be released with a note in the [changelog](CHANGELOG.md); tell us if
you'd like to be credited.

## Supported versions

Fixes go into the latest release and `master`. From 1.0 on, the latest 1.x
release is supported; older ones aren't patched.

## What counts as a vulnerability

The built-in tools are a debugger: once a client is connected to a debug
build, `object_invoke`, `object_set`, `qml_eval`, `ui_open` and the input
tools can do anything the application can, by design. They must not ship in
release builds ([release.md](notes/guide/release.md)). So "a connected
client can run code in the application" is not a vulnerability.

These are boundaries Sonde must hold, and a way around one is:

- **Who can connect.** The local socket accepts only the user who runs the
  application. HTTP listens on `127.0.0.1` by default, refuses requests
  whose `Origin` isn't local (DNS rebinding), and checks a bearer token in
  constant time when one is set.
- **Who is let in, in a release build.** An application's session approval
  (`Server::setSessionApproval()`, design
  [0033](notes/design/0033-approving-clients.md)) decides whether a client
  gets anything more than `ping`.
- **What runs without trust.** A QML template or component on disk runs only
  if the user trusts its content (design
  [0023](notes/design/0023-qml-template-library.md)).
- **Robustness against what a client sends.** Malformed HTTP, JSON-RPC or
  tool arguments must not crash the application, corrupt it, or get past
  `ServerLimits`. The parser and dispatch are fuzzed (`tests/fuzz/`).
- **What Sonde does on its own.** Taking stack samples during stalls (design
  [0016](notes/design/0016-main-thread-stack-samples.md)) must never crash or
  deadlock the application.
- **`sonde` and `sonde-bridge`**, which read project files and talk to
  sockets and containers, must not be made to run something their user
  didn't ask for.

Not vulnerabilities, but welcome as ordinary issues: an agent misusing a
tool it was given, a tool that reveals more than its description says (a
documentation bug), and denial of service from a client the user let in.
