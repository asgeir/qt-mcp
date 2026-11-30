#pragma once

/// @file qmltools.h
/// @brief The qml_eval and qml_binding tools, and installQmlTools(): everything in QtMcp::Quick
///        that needs a server.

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

/// @brief Registers qml_binding on @p server.
///
/// qml_binding says which properties of an object are bound now, so an agent
/// can find a binding that an assignment broke. Properties declared in QML
/// are covered through the QML engine debug service, which
/// installQuickIntegration() turns on (design 0022); C++ properties declared
/// BINDABLE through QBindable. It only reads.
QTMCP_QUICK_EXPORT void installQmlBindingTool(Server &server);

/// @brief Registers qml_eval, qml_binding and the QML window tools (installQmlWindowTools()).
/// @return What installQmlWindowTools() returns.
QTMCP_QUICK_EXPORT QmlTemplateTrust *installQmlTools(Server &server);

} // namespace QtMcp
