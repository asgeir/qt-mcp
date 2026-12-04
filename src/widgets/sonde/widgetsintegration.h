#pragma once

/// @file widgetsintegration.h
/// @brief Qt Widgets support for the GUI tools.

#include <sonde/global.h>
#include <sonde/sonde_widgets_export.h>

#include <QtCore/QString>

namespace Sonde {

/// @brief Teaches the GUI tools about Qt Widgets.
///
/// Adds QWidget::grab() screenshots (which work for occluded windows),
/// widget geometry for object targeting, QWidget::childAt() hit-testing, and
/// top-level widgets as object-tree roots. Safe to call more than once.
SONDE_WIDGETS_EXPORT void installWidgetsIntegration();

/// @brief Names the class of the Graphics View items whose QGraphicsItem::type() is @p type,
///        as the tools show them (design 0052): `FlightLabel`, for the agent to find and the
///        specs to match. Without it, an item's class comes from RTTI where the application
///        has RTTI, else from the Qt item class its type() names.
/// @param type The items' type(), such as QGraphicsItem::UserType + 3.
/// @param className The name to show.
/// @since 1.6
SONDE_WIDGETS_EXPORT void nameGraphicsItemType(int type, const QString &className);

} // namespace Sonde
