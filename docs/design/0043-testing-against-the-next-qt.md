# 0043: Testing against the next Qt

| | |
|---|---|
| **Status** | Implemented |
| **Implemented in** | "Test weekly against Qt's next release" (2026-12-04) |
| **Created** | 2026-12-04 |
| **Updated** | 2026-12-04 |
| **Related** | [0024](0024-continuous-integration.md) (CI), [0032](0032-threadsanitizer-in-ci.md) (a Qt built from source, weekly), [0004](0004-gui-integrations-and-input.md) (input), [0022](0022-qml-binding-inspection.md) (the QML debug service) |

## Summary

CI tests Sonde on Qt 6.8 and 6.12, the oldest and newest releases it
supports. Sonde also leans on a few parts of Qt that aren't public API, and
the first sign that one has changed is today a user's bug report after a Qt
release. This design adds a weekly CI job that builds Qt's `dev` branch from
source on Linux and runs Sonde's tests against it, so a break shows up
months before the release that would bring it.

## Motivation

**What Sonde relies on that Qt doesn't promise to keep.** In order of risk:
- **Input** goes through `qt_handleMouseEvent` and `qt_handleKeyEvent`,
  exported from QtGui but not documented ([0004](0004-gui-integrations-and-input.md)).
  Sonde declares them itself, so a changed signature isn't a compile error:
  it is a link error, or worse, a call with the wrong arguments.
- **The QML debug service.** `qml_binding` speaks the QML debug protocol to
  the engine in-process ([0022](0022-qml-binding-inspection.md)): the
  handshake, protocol version 1, and the `QmlDebugger` service's messages.
  Qt changes these with Qt Creator, not with its API.
- **moc's tables.** The signal tracer builds meta-objects at run time in the
  layout moc writes at revision 12 (Qt 6.8). Later Qt has to keep reading
  that revision, but nothing in Sonde's CI would notice if it stopped.
- **Behaviour.** Event delivery, focus, Qt Quick's item tree, the offscreen
  platform: what the unit and smoke tests check, and what changes between
  releases without breaking any API.

**When we would find out today.** Only after a Qt release, when CI's
`QT_LATEST` is moved to it, or when a user on the new Qt reports a bug. Qt
releases twice a year. A beta comes about three months before each release,
but betas exist only for part of the cycle, and only as binaries for the
next release, not for what comes after it.

**What exists to test against** (checked 2026-12-04): no beta or release
candidate of 6.13 is published yet, in `development_releases` or the online
installer's repository. The installer's `qt6_dev` packages are a snapshot from
April 2024. Qt's `dev` branch in git is the only up-to-date source, and only
as source.

**Goals:**
- Find out within a week when a change in Qt breaks Sonde's build or tests.
- Know which Qt commit did it.
- Cost little: no macOS runners, no one's time when nothing breaks.

**Non-goals:**
- Supporting unreleased Qt. A break found here is fixed on master only when
  the fix also works on 6.8 to 6.12; otherwise it waits for the release.
- Testing other platforms against `dev`, or binaries built against 6.8 run
  on a newer Qt (see Alternatives).

## Design

### A weekly workflow, `qt-next.yml`

Saturdays, and by hand. One Linux job (`ubuntu-24.04`), not part of the CI
that runs on every push, so it never blocks a merge or a release.

1. **Get Qt.** Clone `qt5.git` at `dev`, shallow, and from it the
   submodules `qtbase`, `qtshadertools` and `qtdeclarative` at the commits
   it pins (decision 2). Record the four commits in the job's summary.
2. **Build Qt** into a prefix, release build, without tests or examples,
   trimmed as the TSan image is: no OpenGL, xcb, D-Bus or GLib; offscreen
   only. About 1.5 to 2.5 hours on a hosted runner, from scratch each week
   (decision 4).
3. **Build Sonde** against it, warnings not as errors (decision 6).
4. **Test**: `tools/check.py test` (unit tests and smoke test) and
   `tools/check.py smoke-threaded`, as the CI's test job does.
5. **Report.** The job fails if Qt's build fails, Sonde's build fails, or a
   test fails, and its summary says which of the three it was. New compiler
   warnings, such as deprecations, are listed in the summary without failing
   the job.

### The script, `tests/qt-next/run.py`

The workflow calls one script, which also runs on a developer's Linux or
macOS machine: `python3 tests/qt-next/run.py --work <dir>`. It clones or
updates Qt in `<dir>`, builds it, builds and tests Sonde against it, and
prints the same summary. A second run reuses `<dir>`'s Qt if the pinned
commits haven't changed. That keeps the workflow small, and lets whoever
fixes a break reproduce it with one command.

### When it fails

The scheduled run's failure reaches the maintainer as GitHub's usual
notification. Then:
- **Qt didn't build:** Qt's `dev` is broken or needs something the runner
  lacks. Usually fixed in Qt within days; nothing to do unless it lasts.
- **Sonde didn't build, or a test failed:** look at the Qt commits since the
  last good run (the summary has both pins). If Sonde was relying on
  something Qt doesn't promise, fix Sonde so it works on both. If Qt broke
  something it does promise, report it to Qt (the maintainer's call).
- A break that can't be fixed yet is written down in the changelog's
  "Unreleased" section under "Known issues with Qt's next release", so it
  isn't forgotten before the release that brings it.

### Cost

One Linux runner for about 2 to 3 hours a week. Linux runners aren't scarce,
and a public repository's are free. No cache, so it doesn't push the other
jobs' caches out. No macOS or Windows runner.

### Guides

- [developing.md](../guide/developing.md): a section under "Continuous
  integration" on the new workflow, what a failure means, and the local
  command; and a step in "Making a release".
- The header comment of `qt-next.yml`, like the other workflows'.

## Implementation notes

- **Qt's top-level build.** `run.py` configures `qt5.git` itself with
  `-submodules qtbase,qtshadertools,qtdeclarative`, one build for the three,
  instead of a build per module as the TSan image does. qtdeclarative's
  optional dependencies (qtimageformats, qtlanguageserver, qtsvg) aren't
  fetched, and configure skips them.
- **Linux only options.** The trimmed configure options (no OpenGL, xcb,
  D-Bus, GLib or OpenSSL) apply on Linux; on macOS the defaults are used.
  The tests run with `QT_QUICK_BACKEND=software` on both.
- **Warnings.** Sonde is configured with `--compile-no-warning-as-error`,
  which overrides the `COMPILE_WARNING_AS_ERROR` property its targets set.
- **Sonde's build directory** is `build-qt-next/` in the checkout, because
  `check.py` names build directories relative to it.
- **First run,** on macOS (Apple silicon) on 2026-12-04, against `dev` at
  qtbase ff34808b1c51 (Qt 6.13.0): passed, with no compiler warnings, in 9
  minutes, Qt's build included.
- **First run on GitHub,** by hand on 2026-12-04 (run 47322702573): passed,
  no compiler warnings, in 48 minutes on `ubuntu-24.04`, Qt's build
  included: well under the two to three hours estimated above.

## Decisions as proposed

1. **What to test against.** Settled; see below.
2. **Which commits of `dev`.** Settled; see below.
3. **Platform.** Settled; see below.
4. **Building Qt.** Settled; see below.
5. **Schedule.** Settled; see below.
6. **Warnings.** Settled; see below.
7. **What runs.** Settled; see below.
8. **When it fails.** Settled; see below.
9. **Releases.** Settled; see below.

The options as proposed, with the recommendation first:

1. **What to test against:** Qt's `dev` branch, built from source.
   *Alternatives:* the next release's branch (`6.13`) once it exists, which
   is quieter but starts only about four months before the release; or
   published betas, which exist only for about three months per release.
   `dev` gives the earliest warning, and is the only one that exists now.
2. **Which commits of `dev`:** the ones `qt5.git`'s `dev` pins for each
   module, which Qt's own CI has tested together. *Alternative:* each
   module's newest `dev` commit, a few days newer, but not always buildable
   together.
3. **Platform:** Linux only, GCC, on the runner itself (no container). The
   unpublished entry points and the debug protocol are the same code on
   every platform. *Alternatives:* add Windows (an MSVC build of Qt takes
   longer, and Windows runners are slower); add macOS (runners are scarce);
   build in a container like the TSan image (a published image to maintain,
   for a Qt that changes every week).
4. **Building Qt:** from scratch every week, no cache. *Alternatives:* a
   ccache in the Actions cache (a Qt build fills several GB of the
   repository's 10 GB, evicting the other jobs' caches); a published image
   rebuilt weekly, as TSan's is (two workflows instead of one).
5. **Schedule:** weekly, Saturdays, and by hand. *Alternative:* nightly,
   which finds a break a few days sooner, for seven times the runner time.
6. **Warnings:** not errors here; new ones listed in the summary. Qt
   deprecates APIs on `dev` long before removing them, and Sonde has to keep
   using some of them while it supports 6.8. *Alternative:* warnings as
   errors, as everywhere else, which would fail the job for every new
   deprecation.
7. **What runs:** the unit tests, the smoke test and the threaded smoke
   test. *Alternatives:* also the package test (it checks CMake packaging,
   which `dev` rarely changes), lint (checks Sonde's code, not Qt's), the
   chaos and Docker tests (they don't depend on Qt's version).
8. **When it fails:** GitHub's notification and the job summary; known
   breaks listed in the changelog until fixed. *Alternative:* the workflow
   opens or updates a GitHub issue itself, which needs write permission for
   issues and adds an issue for every transient break of `dev`.
9. **Releases:** a failing `qt-next` run doesn't block a Sonde release; the
   release checklist reads the latest run and makes sure any break is in
   the changelog's known issues.

## Decisions

All nine settled as recommended (2026-12-04).

1. **What to test against:** Qt's `dev` branch, built from source.
2. **Which commits of `dev`:** the ones `qt5.git`'s `dev` pins for each
   module, which Qt's own CI has tested together.
3. **Platform:** Linux only, GCC, on the runner itself (no container). The
   unpublished entry points and the debug protocol are the same code on
   every platform.
4. **Building Qt:** from scratch every week, no cache.
5. **Schedule:** weekly, Saturdays, and by hand.
6. **Warnings:** not errors here; new ones listed in the summary. Qt
   deprecates APIs on `dev` long before removing them, and Sonde has to keep
   using some of them while it supports 6.8.
7. **What runs:** the unit tests, the smoke test and the threaded smoke
   test.
8. **When it fails:** GitHub's notification and the job summary; known
   breaks listed in the changelog until fixed.
9. **Releases:** a failing `qt-next` run doesn't block a Sonde release; the
   release checklist reads the latest run and makes sure any break is in the
   changelog's known issues.

## Alternatives considered

- **Binaries built against 6.8, run on `dev`.** This is how most users meet
  a new Qt: their application, and Sonde, built against an older Qt, then
  run on a newer one. Qt promises binary compatibility within Qt 6 for its
  public API. What it doesn't promise, the unpublished entry points and moc's
  revision 12, a source build against `dev` exercises too: the signal tracer
  writes revision 12 tables whatever Qt it is built with, and a changed input
  function fails at link time. Mixing builds would need two Qt builds per run
  and gain little.
- **Doing nothing until the release.** Qt's betas and release candidates
  come two to three months before a release, and CI could try each by hand.
  But they are only published for part of the year, and someone has to
  remember.
- **Qt's own CI (Coin).** Qt tests some third-party projects in its CI.
  That is for projects in Qt's own repositories, not for this one.

## References

- `qt5.git` and its pinned submodules: https://code.qt.io/cgit/qt/qt5.git/
- [0032](0032-threadsanitizer-in-ci.md): Qt built from source in CI, and what it
  costs.
