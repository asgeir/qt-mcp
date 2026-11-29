#pragma once

/// @file introspectiontools.h
/// @brief Installer for the QObject introspection tools.

#include <qtmcp/server.h>

namespace QtMcp {

/// @brief Registers the QObject introspection tools on @p server.
///
/// - object_tree: print the object tree (or a subtree)
/// - object_inspect: list an object's properties, signals, slots and invokables
/// - object_set_property: set a property
/// - object_invoke: invoke a slot, signal or Q_INVOKABLE with JSON arguments
///
/// Objects are addressed with ObjectTree specs.
QTMCP_CORE_EXPORT void installIntrospectionTools(Server &server);

} // namespace QtMcp
