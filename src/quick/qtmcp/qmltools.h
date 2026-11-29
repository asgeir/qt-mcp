#pragma once

/// @file qmltools.h
/// @brief The qml_eval tool, and installQmlTools(): everything in QtMcp::Quick that needs a server.

#include <qtmcp/qmlwindowtools.h>
#include <qtmcp/qtmcp_quick_export.h>
#include <qtmcp/server.h>

namespace QtMcp {

/// @brief Registers qml_eval on @p server.
///
/// qml_eval evaluates a JavaScript expression in the QML context of an object
/// declared in QML, as a binding on it would: its ids, properties, context
/// properties and imports are in scope. A watchdog interrupts expressions that
/// run longer than the time limit (QJSEngine::setInterrupted()), so a runaway
/// loop doesn't freeze the application. Like object_invoke, it runs client
/// code: install it in debug builds only.
QTMCP_QUICK_EXPORT void installQmlEvalTool(Server &server);

/// @brief Registers qml_eval and the QML window tools (installQmlWindowTools()).
QTMCP_QUICK_EXPORT void installQmlTools(Server &server);

} // namespace QtMcp
