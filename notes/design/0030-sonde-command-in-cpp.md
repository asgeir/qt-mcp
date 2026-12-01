# 0030: The `sonde` command in C++

| | |
|---|---|
| **Status** | Implemented |
| **Created** | 2026-12-01 |
| **Updated** | 2026-12-01 |
| **Implemented in** | "Move the template libraries' locations and the trust store to Core" (2026-12-01), "Add the sonde command in C++, without the commands that start processes" (2026-12-01), "Add start, restart, stop, status and log to the C++ sonde" (2026-12-01), "Share the bridge between sonde-bridge and sonde bridge, and port bridge --docker" (2026-12-01), "Build the C++ sonde with Qt 6.8, which can't add a u"" literal to a QString" (2026-12-01), "Fix the C++ sonde's log, and two smoke checks, on Windows" (2026-12-01), "Wait until a stopped application has exited, on macOS too" (2026-12-01), "Switch the install, templates, guides and tests to the C++ sonde" (2026-12-01) |
| **Updates** | [0028](0028-one-command-and-one-directory.md) (the command, in Python), [0010](0010-agent-loop.md) (`sonde-bridge`), [0025](0025-installing-as-a-package.md) (what an install contains) |
| **Related** | [0018](0018-endpoints-per-checkout.md) (instance keys), [0023](0023-qml-template-library.md) (the trust file), [0006](0006-containers.md) (the bridge in containers) |

## Summary

`sonde`, the command an agent and its user drive an application with, is
rewritten from Python into C++, with QtCore and QtNetwork only. It uses the
library's own code for everything the two must agree on: instance keys,
canonical paths, the configuration directory, the project's QML library and
the trust file. `sonde-bridge` becomes part of it. The commands, options,
files and output stay as [0028](0028-one-command-and-one-directory.md)
defined them, so nothing changes for a user except how `sonde` is installed
and where it is found.

## Motivation

**The copies diverge.** `tools/sonde` repeats, in Python, logic the library
has in C++, because the two must agree byte for byte:

- the instance key of an executable (`Instance::keyBits()`), which decides
  each checkout's socket name and port ([0018](0018-endpoints-per-checkout.md));
- the canonical path it is computed from (`QFileInfo::canonicalFilePath()`);
- the configuration directory, the project's QML library and the trust file
  ([0023](0023-qml-template-library.md)), so that `sonde trust` writes what
  the application reads;
- `{instance}` expansion, port ranges and their defaults.

Every one of these copies has differed from the library at least once:
backslashes in keys and 8.3 short names on Windows, the configuration
directory before the rename, the path spelling macOS gives. Each was found by
a test after the fact. A test can compare the outputs, but not every input
on every platform. Sharing the code removes the class of bug.

**Python is a dependency only `sonde` has.** Everything else a user needs is
what they already have to build a Qt application. On Windows in particular,
Python is often missing or is the Store stub. And `sonde-bridge` already
exists in C++ because a container may have no Python.

**Two programs where one would do.** `sonde bridge` exists only to start
`sonde-bridge` with the right arguments. With both in C++ they can be one.

**Non-goals:**
- Changing the command's interface, files or output. 0028's design stands;
  this is a port.
- A GUI, or anything that needs QtGui: `sonde` runs on headless machines
  and in containers.
- Publishing to PyPI (0028 mentioned it): there is no Python package left to
  publish.

## Design

### The program

- **One executable, `sonde`**, built by a new CMake option
  `SONDE_BUILD_CLI` (default ON, as `SONDE_BUILD_BRIDGE` is now), from
  `tools/cli/` (sources) with QtCore and QtNetwork, C++17. (Not
  `tools/sonde/`: the Python `tools/sonde` stays a release, as a stub.) The target is
  `sonde-cli`, with output name `sonde`, so it can't clash with an
  application's own `sonde` target in a project that adds Sonde with
  `add_subdirectory` or `FetchContent`.
- **It links `Sonde::Core` statically** and uses its private headers, as the
  tests do. That is how it shares the code above. It does not link Gui,
  Widgets or Quick.
- **The commands are the same**, with the same options, files under
  `.sonde/`, exit statuses and messages: `start`, `restart`, `stop`,
  `status`, `log`, `endpoint`, `bridge` (also `--docker`), `tools`,
  `describe`, `call` (and `sonde TOOL`), `session --reset`, `trust`,
  `migrate`, `--version`, and `sonde-NAME` from `PATH` for any other name, as
  git does.

### What moves into Sonde::Core

The trust store and the library locations are in `Sonde::Quick` today
(`qmltemplates.cpp`), although only `LibraryGuard` and the QML-facing parts
need QtQml. The rest moves to `Sonde::Core`, as private code:

- `configDirectory()`, `Locations` and `locate()` (the project and user
  libraries, and the trust file);
- `TrustStore` and `sha256()`;
- what `sonde trust` needs to list a library's files and name them as the
  application does.

`Sonde::Quick` keeps `LibraryGuard`, `QmlTemplateTrust` and the tools, and
calls the moved code. Nothing public changes: these are private
declarations, and the installed headers stay as they are.

`Instance::keyBits()`, `canonicalPath()`, `expandLocal()`, `portRange()` and
`expandHttp()` are in Core already.

### `sonde-bridge`

`sonde bridge` runs the bridge in the same process, instead of starting
another program. **`sonde-bridge` stays as a name**: in containers, in MCP
client configurations people already have, and in the docs. It could become
either of these (Decision 1 chose (a)):

- **(a)** a second, small executable built from the same bridge sources
  (QtCore and QtNetwork, no Sonde::Core), as now; or
- **(b)** `sonde` itself, installed a second time (or linked) under the name
  `sonde-bridge`, which behaves as `sonde bridge --socket` when started under
  that name, as busybox does.

(a) keeps the container's program as small as it is now, and changes
nothing for containers. (b) is one program to build and install. See
Decisions.

### Platform code

What Python's standard library gave for free, `sonde` does itself, in one
file per concern:

| What | POSIX | Windows |
|---|---|---|
| Start the application, detached, in its own group | `QProcess` with `setChildProcessModifier()` calling `setsid()` | `QProcess::startDetached()` with `CREATE_NEW_PROCESS_GROUP` |
| Stop it and what it started | `kill(-pgid, SIGTERM)`, then `SIGKILL` | a job object, or `taskkill /T /F` as now |
| Is the pid still ours? (start time) | `/proc/<pid>/stat` (Linux), `proc_pidinfo` (macOS) | `GetProcessTimes` |
| Replace the process (`bridge --docker`) | `execvp` | run `docker` with forwarded channels, and exit with its status |

Each row is a few dozen lines, and each is covered by the smoke test, which
already runs `start`, `stop` and `restart` on all three platforms.

### Finding `sonde`

`tools/sonde` runs from a checkout with no build. The C++ `sonde` has to be
built first, which changes how projects and templates find it:

- **Installed** ([0025](0025-installing-as-a-package.md)): `<prefix>/bin/sonde`,
  on `PATH`. Unchanged.
- **Added to a project's build** (`add_subdirectory`, `FetchContent`): the
  program goes to the top of the project's build directory,
  `<build>/sonde`, whatever the platform, so templates can name one path:
  `${workspaceFolder}/build/sonde restart` (VS Code),
  `$PROJECT_DIR$/cmake-build-debug/sonde restart` (CLion). Building the
  application builds it too.
- **Sonde's own checkout:** `build/sonde`, likewise.

The templates and `agent-instructions.md` change accordingly. An agent's
instructions name the path once, so this is one edit per project.

### Tests

- **The smoke test is the acceptance test.** `tests/smoke/project.py` and
  `transports.py` already drive every command through the program; they
  change only in how they start it (`build/sonde` instead of
  `python tools/sonde`). The Python tests stay Python: they need Python to
  run, but users don't.
- **New unit tests** for what had none on its own: merging `config.json`
  with `local.json`, `{instance}` expansion against `endpoint.json`, the
  trust store's reading and writing, and the platform code's pid checks.
- **The comparisons stay.** The tests that check `sonde`'s instance keys
  and paths against the application's keep running; with one copy of the
  code they can't disagree any more, but they guard the wiring.

### Until the next release after it

`tools/sonde` (Python) stays for one release, as `qtmcp-run` did for 0.5. It
prints that it is replaced, and where the built `sonde` is if it can find
one, then runs it. It no longer has its own copies of anything. The release
after removes it.

### What changes with it

- `CMakeLists.txt` (`SONDE_BUILD_CLI`), `tools/cli/` (the sources),
  `cmake/SondeInstall.cmake` (installing `sonde`, and `sonde-bridge` per
  Decision 1)
- `src/core/` gains the trust store and library locations from
  `src/quick/qmltemplates.cpp`
- `templates/` (the VS Code and CLion tasks, `agent-instructions.md`), the
  guides that show `python3 .../tools/sonde`, and `README.md`
- `tests/smoke/`, `tests/package_test.py` (the installed `sonde` is a
  program now), `tests/docker_test.py` (`sonde bridge --docker`)
- `CHANGELOG.md`: users find `sonde` in their build directory, or installed

## Plan

In order, each step its own commit, with the smoke test passing on all
three platforms after each:

1. Move the trust store and library locations from Quick to Core, with
   their tests. No change in behaviour.
2. Add the C++ `sonde` with the commands that need no processes: `endpoint`,
   `tools`, `describe`, `call`, `session`, `trust`, `migrate`, `--version`.
   The smoke test runs both, and compares.
3. Add `start`, `stop`, `restart`, `status`, `log` and the platform code.
4. Fold in the bridge (Decision 1), and `bridge --docker`.
5. Switch the templates, guides, install and tests to the C++ `sonde`; turn
   `tools/sonde` into the forwarding stub.

## Decisions

Settled on 2026-12-01:

1. **`sonde-bridge` stays a second, small executable** (option (a) above),
   built from the same bridge sources as `sonde bridge`, with QtCore and
   QtNetwork only. In containers, its size and few dependencies are the
   point.
2. **A project's build puts `sonde` at the top of its build directory**,
   `<build>/sonde`, so the templates have one stable path.
3. **`tools/sonde` stays for one release** as a stub that says it is
   replaced, names the built `sonde` if it finds one, and runs it. The
   release after removes it.
4. **It ships in 0.8.0**, since how users find `sonde` changes.

## Implementation notes

What differs from the design, or wasn't settled in it:

- **Core's trust code** is `Sonde::Trust`, in `src/core/trust_p.h` and
  `trust.cpp`. The store can also list and revoke grants, and re-point them
  (`repath()`) for `migrate`. `portRange()` and `expandHttp()` were not in
  Core after all, and were added. The private functions `sonde` and
  Sonde::Quick share are exported, for shared builds on Windows.
- **Starting the application:** a new session on POSIX through
  `QProcess::setUnixProcessParameters()` (not `setChildProcessModifier()`),
  and `CREATE_NEW_PROCESS_GROUP` through QProcess on Windows. `stop` uses
  `taskkill /T /F` on Windows, as the Python did, not a job object.
- **Is the pid still ours, on macOS:** `sysctl(KERN_PROC)`, as `ps` reads it,
  not `proc_pidinfo()`, which fails while a process exits although it still
  holds its socket and port. On POSIX, a process that can be signalled counts
  as gone only once it is a zombie.
- **The port check** requires a peer: `QTcpSocket` can report a refused
  connection as connected.
- **On Windows, the application gets `QT_FORCE_STDERR_LOGGING=1`,** unless
  the environment or the configuration sets it. Without a console, Qt sends
  its messages to the debugger, and `.sonde/state/app.log` stayed empty.
- **The bridge** is a small library (`tools/bridge/bridge.cpp`), which
  `sonde-bridge` and `sonde bridge` both run. `sonde bridge` runs it in its
  own process, unless the configuration's `"bridge"` names a program to run.
- **The comparisons with the Python `sonde`,** which steps 2 to 4 ran in the
  smoke test, became direct checks of the same output, files and exit
  statuses when the Python went. The checks that the application and `sonde`
  compute the same instance key stay.
- **The install** puts the program in `bin/`, with an RPATH to `lib/` for
  shared builds. The word list is built in, so only its license is
  installed, as `LICENSE.wordlist` beside Sonde's.
- **The docker CI job** builds `sonde` on the host (Qt 6.8, Core and Network
  only), since `tests/docker_test.py` runs `sonde bridge --docker` there.
- **The CLion template** runs `./cmake-build-debug/sonde restart`, relative to
  its working directory (`$PROJECT_DIR$`), which works in the shells CLion
  runs scripts with.
- **The stub** prints which program it runs, and how to build one if it
  finds none (exit status 3).

## Alternatives considered

- **Keep Python, and test the copies harder:** compare the Python and C++
  answers for many generated paths on every platform. That would catch more
  differences, but never all, and every new piece of shared logic would need
  its own copy and comparison. It also keeps Python as a dependency.
- **Python calling the library** (a small C++ helper that prints keys and
  paths, called from Python): removes the copies of the key and paths, but
  not of the trust store or the configuration, and adds a third program.
- **A Python extension module** built against Sonde::Core: one copy of the
  logic, but a compiled module per Python version and platform, which is
  harder to install than a program.
- **Another language** (Go, Rust): one static binary, but a second
  toolchain, and no way to share the library's code; the copies would stay.
- **Linking Sonde::Quick for the trust store** instead of moving it to Core:
  no library change, but `sonde` would depend on QtQml and QtGui, which a
  headless machine or a container may not have.

## References

- `tools/sonde`, `tools/bridge/main.cpp`
- `src/core/instance_p.h`, `src/quick/qmltemplates_p.h`
- `templates/vscode/tasks.json`, `templates/clion/`, `templates/agent-instructions.md`
- `tests/smoke/project.py`
