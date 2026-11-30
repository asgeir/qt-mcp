# QtMcp API reference

This is the front page of the generated API reference, and a map of the public
API. To generate the reference:

```bash
cmake --build build --target docs
```

then open `build/docs/html/index.html`.

The guides are in the `notes/` directory of the repository; start with
`notes/README.md`. They are written to be read as Markdown and are not part of
the generated reference.

## Public headers

Everything you need is in these headers, included as `<qtmcp/...>`. Anything
else, such as `server_p.h`, is internal and may change without notice.

| Header | Library | Main entry points |
|--------|---------|-------------------|
| `qtmcp/server.h` | QtMcp::Core | QtMcp::Server: listen, register tools and resources, add event sources; QtMcp::ServerLimits: caps on sessions, connections, request size and time, concurrent calls, and in WorkerThread mode the time the main thread has to start one; QtMcp::ServerThreading: transports on a worker thread |
| `qtmcp/types.h` | QtMcp::Core | QtMcp::ToolDefinition, QtMcp::ToolResult, QtMcp::ToolCall, QtMcp::ResourceDefinition, QtMcp::ResourceContents, QtMcp::Event, QtMcp::LogLevel |
| `qtmcp/eventsource.h` | QtMcp::Core | QtMcp::EventSource |
| `qtmcp/logeventsource.h` | QtMcp::Core | QtMcp::LogEventSource |
| `qtmcp/stalleventsource.h` | QtMcp::Core | QtMcp::StallEventSource: events when the main thread was blocked |
| `qtmcp/objecttree.h` | QtMcp::Core | QtMcp::ObjectTree: object specs, tree providers, QVariant/JSON conversion |
| `qtmcp/schema.h` | QtMcp::Core | QtMcp::Schema: helpers for tool argument schemas |
| `qtmcp/introspectiontools.h` | QtMcp::Core | QtMcp::installIntrospectionTools(), QtMcp::installSignalTools(), QtMcp::installStateTools() |
| `qtmcp/guitools.h` | QtMcp::Gui | QtMcp::installStandardTools(), QtMcp::installWindowTools(), QtMcp::installInputTools(), QtMcp::installActionTools(), QtMcp::installModelTools() |
| `qtmcp/guiintegration.h` | QtMcp::Gui | QtMcp::GuiIntegration, QtMcp::Gui |
| `qtmcp/widgetsintegration.h` | QtMcp::Widgets | QtMcp::installWidgetsIntegration() |
| `qtmcp/quickintegration.h` | QtMcp::Quick | QtMcp::installQuickIntegration() |
| `qtmcp/qmlwindowtools.h` | QtMcp::Quick | QtMcp::installQmlWindowTools(): ui_open_qml, ui_close, qml_templates, qml_template_save, qml_template_delete |
| `qtmcp/qmltemplatetrust.h` | QtMcp::Quick | QtMcp::QmlTemplateTrust, QtMcp::TrustRequest, QtMcp::TrustFile: asking the application's user to trust a QML template |
| `qtmcp/qmltools.h` | QtMcp::Quick | QtMcp::installQmlTools() (qml_eval, qml_binding and the window tools), QtMcp::installQmlEvalTool(), QtMcp::installQmlBindingTool() |

## The shortest working example

```cpp
QtMcp::Server mcp;
QtMcp::installWidgetsIntegration();
QtMcp::installStandardTools(mcp);
mcp.listenFromEnvironment();   // QTMCP_HTTP=8765 or QTMCP_LOCAL=name
```

## Internal code in this reference

The reference also documents internal classes (such as QtMcp::ServerPrivate,
QtMcp::HttpTransport and QtMcp::ToolCallPrivate), test helpers (QtMcpTest) and
the examples, because the project requires every class and function to be
documented. These are for contributors. Don't use them from application code.
