#pragma once

/// @file quickintegration.h
/// @brief Qt Quick support for the GUI tools.

#include <qtmcp/qtmcp_quick_export.h>

namespace QtMcp {

/// @brief Teaches the GUI tools about Qt Quick.
///
/// Adds QQuickWindow::grabWindow() screenshots, item geometry for object
/// targeting, item hit-testing, and the visual item tree
/// (QQuickItem::childItems()) in the object tree. Safe to call more than once.
QTMCP_QUICK_EXPORT void installQuickIntegration();

} // namespace QtMcp
