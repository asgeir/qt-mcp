# QtMcp

An embeddable [Model Context Protocol](https://modelcontextprotocol.io) server
for Qt 6.8+ applications, meant as a drop-in debugging aid: an AI agent (or
any MCP client) can look at your running app, inspect its objects, drive it
with synthetic input and read its log.

The core depends only on QtCore and QtNetwork. It speaks JSON-RPC through
`QJsonDocument` over `QTcpServer` (MCP Streamable HTTP) and `QLocalServer`
(newline-delimited JSON). The GUI tools sit in separate libraries.

| Target           | Depends on        | Provides |
|------------------|-------------------|----------|
| `QtMcp::Core`    | Core, Network     | `Server`, transports, tool/resource API, event sources, `LogEventSource`, QObject introspection tools |
| `QtMcp::Gui`     | + Gui             | window listing, screenshots, mouse/keyboard injection |
| `QtMcp::Widgets` | + Widgets         | `QWidget::grab()` screenshots, widget geometry and hit-testing |
| `QtMcp::Quick`   | + Quick           | `QQuickWindow::grabWindow()`, item geometry, the visual item tree |
| `qtmcp-bridge`   | Core, Network     | stdio ⇄ `QLocalSocket`, for stdio-only MCP clients |

**Documentation:** this README is a quick overview. The full guides live in
[notes/](notes/README.md):
[using the library](notes/guide/using.md),
[how it works](notes/guide/architecture.md),
[developing and testing](notes/guide/developing.md), and
[reviewing changes](notes/guide/reviewing.md), plus
[letting an agent build, restart and check your app](notes/guide/agent-loop.md)
(with VS Code and CLion templates),
[applications in Docker containers](notes/guide/containers.md) and
[an MCP interface in release builds](notes/guide/release.md). To see what it can do, follow
[the walkthrough](notes/examples/invisible-overlay.md), which diagnoses a real
UI bug step by step, and [the packet-lag walkthrough](notes/examples/packet-lag.md),
where the agent draws its own QML window inside the app to find a network
timing bug. [The widgets-to-QML walkthrough](notes/examples/widgets-to-qml.md)
has the agent port a Qt Widgets window to Qt Quick while the app runs.

## Drop it in

```cmake
add_subdirectory(qt-mcp)            # or FetchContent
target_link_libraries(myapp PRIVATE QtMcp::Widgets)   # or QtMcp::Quick / QtMcp::Gui / QtMcp::Core
```

```cpp
#include <qtmcp/server.h>
#include <qtmcp/guitools.h>
#include <qtmcp/widgetsintegration.h>   // or quickintegration.h

QtMcp::Server mcp;
QtMcp::installWidgetsIntegration();     // or installQuickIntegration()
QtMcp::installStandardTools(mcp);       // log events + introspection + window + input tools
mcp.listenFromEnvironment();            // does nothing unless QTMCP_* variables are set
```

`listenFromEnvironment()` keeps the server switched off in normal runs:

| Variable      | Meaning |
|---------------|---------|
| `QTMCP_HTTP`  | `8765` or `127.0.0.1:8765`: Streamable HTTP endpoint at `/mcp` |
| `QTMCP_LOCAL` | local socket name, e.g. `myapp-mcp` |
| `QTMCP_TOKEN` | if set, HTTP requests need `Authorization: Bearer <token>` |

You can also call `listenHttp()` / `listenLocal()` directly.

## Connect a client

Claude Code, over HTTP:

```bash
QTMCP_HTTP=8765 ./myapp &
claude mcp add --transport http myapp http://127.0.0.1:8765/mcp
```

Any stdio client, over the local socket (`--wait` lets the client start before the app;
`--wait-timeout <seconds>` gives up after a while; `--reconnect` also keeps the
connection working when the app restarts):

```bash
QTMCP_LOCAL=myapp-mcp ./myapp &
claude mcp add myapp -- /path/to/qtmcp-bridge --reconnect myapp-mcp
```

## Built-in tools

| Tool | What it does |
|------|--------------|
| `app_info` | name, version, pid, Qt version, platform, screens, focus |
| `list_windows` | top-level windows: id, class, title, geometry, focus |
| `window_resize` | resize a window and wait for its layouts to settle |
| `screenshot` | PNG/JPEG of a window or a single widget/item, at logical resolution so image pixels are window coordinates |
| `object_at` | hit-test a window coordinate |
| `object_tree` | indented QObject / widget / Quick item tree; names the hidden subtrees it skips (closed menus first) |
| `list_actions` | every `QAction` (and Quick Controls `Action`) with menu path, shortcut and state, closed menus included |
| `object_inspect` | properties with values (bound `BINDABLE` ones marked), signals, slots, invokables |
| `object_set_property` | write a property (enums by name, geometry as `{x,y,width,height}`, gadgets such as `QGeoCoordinate` as an object of their properties) |
| `object_invoke` | call a slot or `Q_INVOKABLE` with JSON arguments |
| `object_layout` | why a widget or item has its size and place: hints, policies, layouts, anchors, clipping, what covers it |
| `layout_overflow` | what sticks out of a panel or window, and why; popups that run off it |
| `model_read` / `model_locate` | the data in tables, lists, trees and combo boxes (item models), and where a cell is on screen |
| `app_status` | is the main thread responding, and if not, for how long (answers during a freeze in WorkerThread mode) |
| `wait_until` | wait for a property value, or for an object to appear or go |
| `state_snapshot` / `state_diff` | what an action changed: new and destroyed objects, changed property values |
| `qml_eval` | evaluate JavaScript in a QML object's context (QtMcp::Quick) |
| `qml_binding` | which properties of a QML object are bound now, to find a binding an assignment broke (QtMcp::Quick) |
| `signal_watch` / `signal_unwatch` | record each emission of a signal (with its arguments) as an event |
| `signal_trace` / `signal_trace_stop` | record every signal a subtree emits while you act, without naming them, and summarize what fired |
| `ui_open_qml` / `ui_close` | open a window of the agent's own, written in QML and bound to live objects, e.g. to visualize what the app is doing (QtMcp::Quick, `installQmlTools()`) |
| `qml_templates` / `qml_template_save` / `qml_template_delete` | keep such windows as named templates in the project or the user's library, and open them again by name once the user trusts them |
| `mouse_click` / `mouse_move` / `mouse_drag` / `mouse_scroll` | pointer input at coordinates or on an object; reports which objects actually received the press or wheel event, and says so when the targeted object didn't |
| `key_press` | `QKeySequence` syntax (`Ctrl+S`, `Shift+Tab`, `Ctrl+K, Ctrl+C`); shortcuts fire; reports which object or shortcut took the keys |
| `type_text` | type a string into the focused (or given) object |
| `events_read` / `events_wait` | read the event buffer, or wait for a matching event |

Objects are addressed by *specs*: an `@0x…` id from `object_tree`, an
objectName or class name, `Class#name`, `Class[prop=value]` (for example
`QPushButton[text=Save]`; mnemonic `&` is ignored), or a `/`-separated path of
these.

Events from each `EventSource` also go out as MCP log notifications (filtered
by `logging/setLevel`) and as a subscribable resource, `events://<source>`.
`LogEventSource` installs a Qt message handler, chains to the previous one, and
follows your `QLoggingCategory` rules.

## Extending

```cpp
// Synchronous tool
QtMcp::ToolDefinition def;
def.name = "document_stats";
def.description = "Word and page count of the open document";
def.inputSchema = QtMcp::Schema::object({});   // <qtmcp/schema.h>; no arguments
mcp.addTool(def, [&](const QJsonObject &args) {
    return QtMcp::ToolResult::structured({{"words", doc.wordCount()}, {"pages", doc.pageCount()}});
});

// Asynchronous tool: answer whenever you like; call.context() lives until then.
mcp.addAsyncTool(renderDef, [&](const QtMcp::ToolCall &call) {
    connect(&renderer, &Renderer::finished, call.context(), [call](const QImage &img) {
        call.finish(QtMcp::ToolResult::image(toPng(img), "image/png"));
    });
    call.reportProgress(0, 100);
    renderer.start(call.arguments());
});

// Your own event stream (emitEvent is thread-safe)
auto *net = new QtMcp::EventSource("network");
mcp.addEventSource(net);
net->emitEvent(QtMcp::LogLevel::Warning, "Request timed out", "api", {{"url", url}});

// Resources
mcp.addResource({"app://config", "config", {}, "Current settings", "application/json"},
                [&](const QString &) { return QtMcp::ResourceContents::fromText(configJson(), "application/json"); });
```

To support another UI toolkit built on QtGui (for example a custom scene
graph), implement `QtMcp::GuiIntegration` and pass it to
`Gui::registerIntegration()`. To show non-QObject children in the object
tree, use `ObjectTree::addChildrenProvider()`.

## Protocol notes

- Negotiates MCP `2025-11-25`, `2025-06-18`, `2025-03-26` and `2024-11-05`.
  The HTTP transport follows the 2025-03-26+ Streamable HTTP spec; older
  clients can use the local socket.
- HTTP: `POST /mcp` returns `application/json`. `GET /mcp` with
  `Accept: text/event-stream` opens the notification stream. `DELETE /mcp`
  ends the session. Sessions use `Mcp-Session-Id` and expire after 30 minutes
  idle without a stream.
- Supports tool `listChanged`, resource `subscribe`/`listChanged`,
  `logging/setLevel`, progress notifications and cancellation. Input that
  fails the tool's schema check (unknown arguments, required fields, types,
  enums) comes back as a tool error, so the model can correct itself. Unlike
  plain JSON Schema, an argument a schema's `properties` doesn't list is
  refused unless `additionalProperties` is `true` or a schema, so a misspelt
  argument isn't silently dropped.

## Security

This is a remote-control port into your process: `object_set_property` and
`object_invoke` can do anything your app can do. By default:

- HTTP binds to `127.0.0.1`. Requests whose `Origin` is not localhost are
  rejected, which guards against DNS rebinding from web pages.
- The local socket only accepts the current user (`QLocalServer::UserAccessOption`).
- `QTMCP_TOKEN` adds bearer-token auth, checked in constant time.
- `ServerLimits` (`setLimits()`) caps sessions, connections, request size,
  request time and concurrent tool calls.
- The HTTP parser and JSON-RPC dispatch are fuzzed (`tests/fuzz/run.py`).

Don't ship the built-in tools in release builds: gate them behind a build
option. If you want an MCP interface in a release, register only your own
narrow tools on `QtMcp::Core`, off by default. See
[notes/guide/release.md](notes/guide/release.md) for what to do and what not
to do.

## Caveats

- Input goes through `qt_handleMouseEvent` / `qt_handleKeyEvent`, the QtGui
  entry points QtTest uses. That gives real QGuiApplication processing:
  double-clicks, enter/leave, popups, modality, shortcuts. These functions
  are exported but not documented API. Wheel events use a plain `QWheelEvent`.
- Native drag-and-drop (`QDrag::exec`) blocks in a platform loop and can't
  be driven by synthetic events.
- Hit-testing in Qt Quick returns the topmost visible item, which can be a
  decoration such as a focus frame. Target by object spec when that matters.
- The screenshot fallback for windows no integration handles is
  `QScreen::grabWindow()`, which may need screen-recording permission on
  macOS.

## Development

```bash
mise install && mise run setup             # pinned tools, configure build/, install the git hooks
mise run test                              # build, GoogleTest unit tests, end-to-end smoke test
mise run check                             # + formatting, clang-tidy, Doxygen, link check (= pre-push hook)
mise run format                            # Qt-style formatting (.clang-format)
```

Without mise: `cmake -S . -B build -G Ninja`, `cmake --build build`,
`ctest --test-dir build`, `python3 tests/smoke_test.py build`, and
`python3 tools/check.py pre-push`. The git hooks (`.githooks/`, installed by
`mise run setup` or `python3 tools/check.py hooks`) check formatting and run
the tests before each commit, and run everything before each push.

- **Libraries** are static by default so the server drops into an
  application without extra files to ship. Set `BUILD_SHARED_LIBS=ON` for
  shared libraries.
- **Unit tests** live in `tests/`: `qtmcp_core_tests` (QtCore/QtNetwork only)
  and `qtmcp_gui_tests` (Widgets and Quick, on the `offscreen` platform). They
  use GoogleTest, which is taken from an installed package if one is found and
  otherwise fetched (v1.17.0) with FetchContent, plus QtTest helpers. The
  tests drive the real transports in-process.
- **Coverage**: configure with `-DQTMCP_COVERAGE=ON` (Clang) and run
  `cmake --build <dir> --target coverage`. It prints a per-file report for the
  libraries and writes an HTML report to `<dir>/coverage/html`.
- **clang-tidy** uses `.clang-tidy`: the bugprone, cert, clang-analyzer,
  concurrency, cppcoreguidelines, misc, modernize, performance, portability
  and readability groups. The few exclusions are documented there; most are
  checks that conflict with Qt idioms.
- **Doxygen** uses `Doxyfile`. Private and internal declarations are checked
  too. GoogleTest case bodies are exempt; test fixtures and helpers are not.

## License

QtMcp is released under the [MIT License](LICENSE). Qt itself is licensed
separately (LGPL, GPL or commercial); check that your use of Qt fits its
license.
