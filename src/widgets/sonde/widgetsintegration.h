#pragma once

/// @file widgetsintegration.h
/// @brief Qt Widgets support for the GUI tools.

#include <sonde/global.h>
#include <sonde/sonde_widgets_export.h>

namespace Sonde {

/// @brief Teaches the GUI tools about Qt Widgets.
///
/// Adds QWidget::grab() screenshots (which work for occluded windows),
/// widget geometry for object targeting, QWidget::childAt() hit-testing, and
/// top-level widgets as object-tree roots. Safe to call more than once.
SONDE_WIDGETS_EXPORT void installWidgetsIntegration();

} // namespace Sonde
