#pragma once

/// @file widgetsintegration.h
/// @brief Qt Widgets support for the GUI tools.

#include <qtmcp/qtmcp_widgets_export.h>

namespace QtMcp {

/// @brief Teaches the GUI tools about Qt Widgets.
///
/// Adds QWidget::grab() screenshots (which work for occluded windows),
/// widget geometry for object targeting, QWidget::childAt() hit-testing, and
/// top-level widgets as object-tree roots. Safe to call more than once.
QTMCP_WIDGETS_EXPORT void installWidgetsIntegration();

} // namespace QtMcp
