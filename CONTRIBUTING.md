# Contributing

Thanks for your interest in Sonde. Bug reports, ideas and pull requests are
welcome.

## Reporting a bug or asking for something

Open an issue, and fill in the form: it asks for what helps most, such as
Sonde's and Qt's versions, the platform, and the MCP client. A security
problem goes through [SECURITY.md](SECURITY.md) instead, not a public issue.

## Changing the code

[developing.md](docs/guide/developing.md) says how to build Sonde, run the
tests, and work with the git hooks; [architecture.md](docs/guide/architecture.md)
says how it fits together. A few rules matter most:

- **A design document comes first** for a change to the architecture, the
  public API, the tools or the `sonde` command, threads or processes, and
  for anything a reviewer would otherwise ask "why this way?" about: a
  numbered document in [docs/design/](docs/design/README.md),
  agreed before the code. [0001](docs/design/0001-design-documents.md)
  explains how.
- **1.x stays source compatible** ([Stability](docs/guide/reference.md#stability)):
  in the C++ API, the tools and their arguments, and the `sonde` command's
  commands and options, add and deprecate; don't rename or remove.
- **Run the checks** before asking for review: `mise run check` (or
  `python3 tools/check.py pre-push`), which the pre-push hook runs too, and
  the [sanitizers](docs/guide/developing.md#sanitizers) if you touched
  parsing, number conversion or object lifetimes.
- **A flaky test is a timing bug** to fix, not to retry or loosen.
- **Say what changed** in the [changelog](CHANGELOG.md)'s "Unreleased"
  section, and update the guides the change touches.

[reviewing.md](docs/guide/reviewing.md) is what a reviewer checks; reading
it first saves a round.

## Licence

Sonde is under the [MIT licence](LICENSE). By contributing, you agree that
your contribution is under it too.
