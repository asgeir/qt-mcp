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
/// - signal_watch / signal_unwatch: see installSignalTools()
/// - wait_until, state_snapshot, state_diff: see installStateTools()
///
/// Objects are addressed with ObjectTree specs.
QTMCP_CORE_EXPORT void installIntrospectionTools(Server &server);

/// @brief Registers signal_watch and signal_unwatch on @p server, and adds the
///        "signals" event source they report to. Called by installIntrospectionTools().
///
/// signal_watch connects to a signal of an object and turns every emission
/// into an event, with the arguments converted to JSON, so a client can check
/// that an action emitted the signals it should (with events_wait). Watches
/// last until signal_unwatch or until the object is destroyed; at most 64 are
/// active at once. Only objects in the server's thread can be watched.
QTMCP_CORE_EXPORT void installSignalTools(Server &server);

/// @brief Registers wait_until, state_snapshot and state_diff on @p server.
///        Called by installIntrospectionTools().
///
/// wait_until waits (asynchronously, checking every 50 ms) for a property
/// value, or for an object to appear or go. state_snapshot records the
/// readable properties of every object in the tree, and state_diff lists what
/// changed since: new and destroyed objects, and changed values.
QTMCP_CORE_EXPORT void installStateTools(Server &server);

} // namespace QtMcp
