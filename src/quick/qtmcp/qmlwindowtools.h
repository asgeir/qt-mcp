#pragma once

/// @file qmlwindowtools.h
/// @brief The ui_open_qml / ui_close tools: windows written in QML by the client.

#include <qtmcp/qtmcp_quick_export.h>
#include <qtmcp/server.h>

namespace QtMcp {

/// @brief Registers ui_open_qml and ui_close on @p server.
///
/// ui_open_qml lets a client (typically an AI agent) open a window of its own
/// inside the application, written in QML, to visualize what is happening:
/// application objects named by object spec are passed in as context
/// properties, so the QML binds to their live properties and signals, and a
/// `qtmcp` object re-emits QtMcp's events as a QML signal. ui_close closes such
/// a window. The windows are ordinary top-level windows, so the other tools
/// (screenshot, object_tree, ...) work on them too.
///
/// The QML runs in an engine of its own, so the windows' lifetime doesn't
/// depend on the application's engines. Works in Qt Widgets applications as
/// well, as long as they link QtMcp::Quick.
///
/// This executes client-supplied code with the application's privileges, like
/// object_invoke: install it in debug builds only.
QTMCP_QUICK_EXPORT void installQmlWindowTools(Server &server);

} // namespace QtMcp
