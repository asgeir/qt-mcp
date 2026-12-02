/// @file help.cpp
/// @brief What `sonde --help` prints: the Python `sonde`'s text, as 0028 defined it.

#include "help.h"

namespace Sonde::Cli {

QString usageText()
{
    // The same text as the Python sonde's, which tests compare.
    return QStringLiteral(
            R"HELP(sonde: drive a Qt application with Sonde in it, for an AI agent (design 0028).

Run the application:
    sonde start          build, stop any copy started earlier, start, wait until Sonde listens
    sonde restart        the same as start
    sonde stop           stop the copy started by sonde
    sonde status         whether it is running, its pid and endpoints
    sonde log [-n N]     the last N lines (default 50) of the application's output
    sonde endpoint       this checkout's endpoints (no application needed)

Connect an MCP client (for .mcp.json):
    sonde bridge                      sonde-bridge --reconnect on this checkout's socket
    sonde bridge --docker CONTAINER [SOCKET] [--user USER] [--timeout SECONDS]
                                      sonde-bridge inside a container: CONTAINER is a name,
                                      an id, a docker ps filter (label=KEY=VALUE,
                                      ancestor=IMAGE), or auto (the one with the socket);
                                      SOCKET defaults to the configuration's "local"

Call tools from the command line (HTTP):
    sonde tools                       the application's tools, one line each
    sonde describe [TOOL ...]         each tool's description and arguments
    sonde call TOOL ['JSON']          call a tool; or just: sonde TOOL ['JSON']
    sonde session --reset             forget the MCP session and start a new one

Stack samples of stalls (design 0016):
    sonde symbolize [FILE] [--json]   name the frames the application couldn't, with addr2line
                                      or atos: in the current and recent stalls (app_status),
                                      or in the JSON in FILE ('-': standard input)

QML templates (design 0023):
    sonde trust NAME...               trust these templates or components (read them first)
    sonde trust --all                 trust every file in the project's QML library
    sonde trust --list                what is trusted, and whether the files still match
    sonde trust --revoke NAME...

    sonde migrate                     move a project's files from the names before 0.5
    sonde --version

Another NAME runs sonde-NAME from PATH, as git does.

Options, before the command:
    --config PATH   the configuration (default: .sonde/config.json in this directory or above)
    --url URL       server for tools/describe/call (default: $SONDE_URL, else this
                    checkout's endpoint, else http://127.0.0.1:8765/mcp)
    --token TOKEN   bearer token, if the server requires one (default: $SONDE_TOKEN)
    --image PATH    where `call` saves an image (default: sonde-<n>.png)

A project keeps its files in .sonde/ at its root:
    .sonde/config.json   how to build and run the application (in git)
    .sonde/local.json    this machine's settings: its keys replace config.json's, and
                         its "env" adds to it (not in git)
    .sonde/state/        pid, logs and endpoint.json (not in git)
    .sonde/qml/          the project's QML templates (in git)
sonde writes .sonde/.gitignore, which leaves out local.json and state/.

The configuration is JSON. Paths and commands are relative to the project's root:

    {
      "build": ["cmake", "--build", "build", "--target", "myapp"],
      "run": ["build/myapp", "--some-option"],
      "env": {"QT_LOGGING_RULES": "myapp.*=true"},
      "local": "myapp-mcp",
      "http": 8765,
      "readyTimeout": 30
    }

"local" and "http" set SONDE_LOCAL and SONDE_HTTP, so the application must call
Server::listenFromEnvironment(). At least one of them is needed. sonde waits
until each one accepts connections. "build" and "env" are optional.

On Windows the program in "run" may leave out .exe, so one configuration serves
every platform.

Several checkouts (development builds only; see release.md): "{instance}" in
"local" becomes this build's instance key, three words such as amber-falcon-tide,
and "http": "{instance}" (or "{instance:9000-9099}") a port chosen by it, so
each checkout gets endpoints of its own from the same configuration:

      "local": "myapp-mcp-{instance}",
      "http": "{instance}"

The key comes from the executable's path; the application computes the same.
If "run" starts a wrapper rather than the application, set "executable" to the
application's path (an .app bundle is run and hashed as the binary inside it).
With {instance}, a port that is taken is skipped: the application takes the
next free one in the range (default 28600-29599), and sonde asks it which.
"bridge" is the path of a bridge program for `sonde bridge` to run instead of
its own (optional: by default sonde runs the bridge itself).

Output is kept short, for agents: one line per step, and the end of the build
or application output only when something failed. Full output is kept in
.sonde/state/.

`trust`: a template opens only if the user trusts its files' content. NAME is a
template's name (frame-times), a component's (Plot, or components/Plot.qml).
The project library is .sonde/qml/ in this checkout, or SONDE_QML_LIBRARY;
--user uses the user library (~/.config/sonde/qml/) instead. The trust file is
~/.config/sonde/trust.json, or SONDE_TRUST_FILE, from this shell's environment:
not the configuration's "env", which may name paths inside a container.

A project set up before 0.5 (.qtmcp-run.json, .qtmcp-run.local.json,
.qtmcp-run/, .qtmcp/qml/): `sonde migrate` moves its files to .sonde/.

Exit status: 0 on success, 1 if the application failed to start or become
ready, 2 if the build failed, 3 for a configuration error.
)HELP");
}

} // namespace Sonde::Cli
