# 0026: Renaming QtMcp to Sonde

| | |
|---|---|
| **Status** | Implemented |
| **Created** | 2026-12-01 |
| **Updated** | 2026-12-01 |
| **Implemented in** | "Rename QtMcp to Sonde" (2026-12-01), "Read the old QTMCP_ environment variables until 0.6" (2026-12-01), "Use the old configuration directory until the new one exists" (2026-12-01), "Keep the old qtmcp name in QML windows and template headers until 0.6" (2026-12-01) |
| **Related** | [0025](0025-installing-as-a-package.md) (the CMake package), [0011](0011-qml-windows.md) and [0023](0023-qml-template-library.md) (names inside QML windows and templates), [0010](0010-agent-loop.md) and [0018](0018-endpoints-per-checkout.md) (the agent loop) |

## Summary

The project is renamed from QtMcp to **Sonde**. A sonde is a probe sent into
an environment to measure it, and that's what the library is: a probe inside
a running Qt application. Every name changes: the repository, the CMake
package and targets, the C++ namespace and headers, macros, environment
variables, the bridge program, and the user configuration directory. Where
Qt is named with it, the docs say "Sonde for Qt".

The C++ and CMake names change outright: there has been no published release
yet. The names that people and agents have set up at runtime keep working for
one release, with a warning: the environment variables, the configuration
directory, and the names agents use inside QML windows.

## Motivation

"Qt" is a registered trademark of The Qt Company. A third-party project whose
name starts with "Qt" can look like an official Qt product, and could have to
change its name later, at a worse time. No official guidance on third-party
names could be found (qt.io/trademarks returned 404 on 2026-12-01). Renaming
now costs the least:
- **There is no published release.** 0.5 is the first, and it changes names
  anyway ([0025](0025-installing-as-a-package.md), and the tool and command
  renames that follow this document).
- **Renaming later would rename twice.** The tool names, the command-line
  tool and the project directory are next to change in 0.5. Doing this first
  means each of them changes once.

**Non-goals:** the tool names (they don't contain the project name), and
merging the command-line scripts into one command and the project files into
one directory. Those are the next design documents in 0.5, and use the new
name from the start.

### Choosing the name

Candidates were checked on 2026-12-01 against PyPI, vcpkg, Conan, Homebrew
and GitHub.

| Name | Result |
|------|--------|
| **Sonde** | Free on vcpkg, Conan and Homebrew. `asgeir/sonde` is free on GitHub. PyPI's `sonde` is an unrelated HTTP rate-limit prober, so a Python package would be `sonde-qt` (free). Chosen: short, distinctive, and describes the library |
| Peekhole | Free everywhere, but less descriptive |
| Innerview | Free everywhere; easily read as "interview" |
| Endoscope | Free on the registries; long, medical, and an unrelated Android app of that name has 700 GitHub stars |
| Common words (Periscope, Lantern, Ferret, Tether, Fathom, ...) | Taken on PyPI and by well-known GitHub projects |

## Design

### The name map

| What | Before | After |
|------|--------|-------|
| GitHub repository | `asgeir/qt-mcp` | `asgeir/sonde` (GitHub redirects the old URLs) |
| CMake project and package | `QtMcp`, `find_package(QtMcp)` | `Sonde`, `find_package(Sonde)` |
| Targets | `QtMcp::Core`, `Gui`, `Widgets`, `Quick` | `Sonde::Core`, `Gui`, `Widgets`, `Quick` |
| Libraries | `QtMcpCore`, ... | `SondeCore`, ... |
| C++ namespace | `QtMcp` | `Sonde` |
| Headers | `<qtmcp/server.h>` | `<sonde/server.h>` |
| Export macros | `QTMCP_CORE_EXPORT`, ... | `SONDE_CORE_EXPORT`, ... |
| CMake options | `QTMCP_BUILD_*`, `QTMCP_INSTALL`, ... | `SONDE_BUILD_*`, `SONDE_INSTALL`, ... |
| Environment variables | `QTMCP_HTTP`, `QTMCP_LOCAL`, `QTMCP_TOKEN`, `QTMCP_THREADED`, `QTMCP_TRUST_FILE`, `QTMCP_QML_LIBRARY`, `QTMCP_QML_DEBUG`, `QTMCP_NON_NATIVE_DIALOGS`, `QTMCP_URL`, ... | `SONDE_HTTP`, `SONDE_LOCAL`, ... (the same names with `SONDE_`) |
| Bridge program | `qtmcp-bridge` | `sonde-bridge` |
| User configuration directory | `~/.config/qtmcp/` (`%LOCALAPPDATA%\qtmcp`) | `~/.config/sonde/` (`%LOCALAPPDATA%\sonde`) |
| Inside QML windows ([0011](0011-qml-windows.md)) | the context property `qtmcp` | `sonde` |
| Template header ([0023](0023-qml-template-library.md)) | `// qtmcp-template` | `// sonde-template` |
| Install paths ([0025](0025-installing-as-a-package.md)) | `include/qtmcp/`, `share/qtmcp/`, `lib/cmake/QtMcp/` | `include/sonde/`, `share/sonde/`, `lib/cmake/Sonde/` |
| Internal names (QML debug socket, object names) | `qtmcp-qmldebug-...`, `qtmcpTemplateTrust` | `sonde-qmldebug-...`, `sondeTemplateTrust` |

The MCP server's name in `serverInfo` is unchanged: it is the application's
name, not the library's.

Left for the next documents in 0.5: `qtmcp-run`, `mcpcall.py` and
`qtmcp-docker-bridge` (to become one `sonde` command), and `.qtmcp-run.json`,
`.qtmcp-run/` and `.qtmcp/qml/` (to become one `.sonde/` directory). Until
then they keep their names, and only refer to the renamed parts (for example,
`qtmcp-run` finds `sonde-bridge`, and sets `SONDE_LOCAL`).

### What keeps working for one release

These are names that people and agents have written down: in shell profiles,
IDE configurations, agent instructions and saved QML. They keep working
through 0.5 and are removed in 0.6. Each use of an old name prints one
warning, naming the new one.

- **Environment variables:** where a `SONDE_*` variable isn't set, the
  library reads the `QTMCP_*` one. The warning goes to Qt's log once per
  variable, and into `app_info`'s `notes`, so an agent sees it too.
- **The user configuration directory:** if `~/.config/sonde/` doesn't exist
  and `~/.config/qtmcp/` does, the library reads the user library and the
  trust file from the old one, and says so in `ui_template_list`. It never moves
  or copies them: the user's trust decisions stay where the user put them,
  and `qtmcp-run trust` writes to whichever directory is in use.
- **Inside QML windows:** the window gets both context properties, `sonde`
  and `qtmcp`. A window whose QML uses `qtmcp` gets a warning in
  `ui_open`'s reply.
- **Template headers:** `// qtmcp-template` is still recognised, with a
  warning in `ui_template_list`. `ui_template_save` writes `// sonde-template`.

Not kept: the C++ namespace and headers, the CMake names, and the bridge's
old name. No published release has had them. An application that follows
`master` changes its includes, `find_package` and `target_link_libraries`
lines, and the IDE templates in `templates/` change with this document.

### The repository

`asgeir/qt-mcp` is renamed to `asgeir/sonde` when the code rename is merged,
in the same push as the URL changes in the docs and the README's badges.
GitHub redirects the old URLs for clones, links and the API. Local checkouts
update their remote with `git remote set-url origin
git@github.com:asgeir/sonde.git`, though the redirect keeps the old one
working.

### Doing it

- **One commit for the mechanical rename,** made with a script that applies
  the name map: identifiers, file and directory names (`src/*/qtmcp/` becomes
  `src/*/sonde/`), and text. It is reviewed as a script and a diff stat, not
  line by line. CI checks it.
- **Separate commits for the compatibility code** above, each with tests:
  the environment variable fallback, the configuration directory fallback,
  and the QML property and template header.
- **The docs:** "QtMcp" becomes "Sonde"; "Sonde for Qt" in the README's
  first line and wherever Qt needs naming with it. The design documents keep
  their history: their text is updated to the new names, and commit subjects
  quoted in them stay as they were written.

## Implementation notes

- **The rename script** replaced `QtMcp`, `QTMCP`, `qtmcp` and `qt-mcp` in
  172 files and moved 21, after protecting quoted commit subjects,
  `qtmcp-run`, `qtmcp-docker-bridge` and the `.qtmcp` directory. It also
  rewrote this document, which must keep the old names; it was restored from
  the commit before. "Sonde" has as many letters as "QtMcp", so the rename
  changed no line's formatting.
- **The widgets-to-QML walkthrough** quotes a template's sha256, which
  changed with the template's header line, and was updated.
- **`app_info` gained a `notes` field** for the old environment variables in
  use. `ui_template_list` has the same `notes` for the old configuration
  directory.
- **GCC's `-Wshadow` failed the first CI run,** on a test's local variable
  called `list` that shadowed a fixture member. Clang and MSVC don't report
  that. Fixed in "Fix a GCC -Wshadow error in a template test" (2026-12-01).
- **Doxygen crashed instead of reporting** three undocumented members of
  the new `environment.cpp`, when run through CMake (a bus error, with no
  warning printed). `check.py` retries a crash without output, so the
  warnings only showed when Doxygen was run directly. Worth a look in
  `check.py`: a crash that repeats should be reported as such.

- **0.6 removed the old names,** right after 0.5, so that new users don't
  start with them: the `QTMCP_` variables (and `app_info`'s notes about
  them), `~/.config/qtmcp`, the `qtmcp` object in QML windows and the
  `// qtmcp-template` header. Removed in "Remove the library's old names: QTMCP_ variables, tools and QML names" (2026-12-01).

## Alternatives considered

- **Keeping QtMcp and asking The Qt Company** (brand@qt.io): possible, but it
  would hold up 0.5 for an answer, and a name that needs permission can lose
  it later.
- **A name with "for Qt" built in** (`sonde-qt` everywhere): longer in every
  identifier, for a distinction the docs can make. `sonde-qt` stays the
  Python package name, where `sonde` is taken.
- **Keeping the old C++ names as aliases** (`namespace QtMcp = Sonde;`,
  forwarding headers, a `QtMcp` CMake package): it would keep the trademark
  in the public API for another release, and there are no published releases
  to be compatible with.
- **Moving the user's configuration directory** on first use: quicker to
  clean up, but it moves the user's trust decisions without asking, and a
  copy of an older build would then lose them.

## References

- [using.md](../guide/using.md), [agent-loop.md](../guide/agent-loop.md),
  [release.md](../guide/release.md)
- `src/quick/qmltemplates.cpp` (`configDirectory()`, `kMarker`),
  `src/quick/qmlwindowtools.cpp` (the `qtmcp` context property)
- `tools/qtmcp-run`, `tools/mcpcall.py`
