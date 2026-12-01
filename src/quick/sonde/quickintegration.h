#pragma once

/// @file quickintegration.h
/// @brief Qt Quick support for the GUI tools.

#include <sonde/global.h>
#include <sonde/sonde_quick_export.h>

namespace Sonde {

/// @brief Teaches the GUI tools about Qt Quick.
///
/// Adds QQuickWindow::grabWindow() screenshots, item geometry for object
/// targeting, item hit-testing, and the visual item tree
/// (QQuickItem::childItems()) in the object tree. Safe to call more than once.
///
/// It also turns on QML debugging, with only the engine debug service,
/// connected to a local socket Sonde opens itself: that is how qml_binding
/// sees which properties declared in QML are bound. Call it after creating
/// the application object and before creating the first QML engine. It is
/// off when SONDE_QML_DEBUG is 0, and when the application was started with
/// -qmljsdebugger (Qt Creator's QML debugger); app_info's
/// "qmlBindingInspection" says whether it is on, and why not. It also has
/// Sonde's log source capture "qt.qml.binding.removal" (bindings broken by
/// assignments) without changing the application's own log output (see
/// LogEventSource::captureCategory()).
SONDE_QUICK_EXPORT void installQuickIntegration();

} // namespace Sonde
