#pragma once

/// @file clickpoint_p.h
/// @brief Private: where to click an object that a click at its centre would miss. A
///        QCheckBox wider than its label ignores a click past the label's end, and its
///        centre is often there. Sonde::Gui doesn't know widgets, so the integration says.

#include <sonde/sonde_gui_export.h>

#include <QtCore/QPointF>

#include <functional>
#include <optional>

QT_BEGIN_NAMESPACE
class QObject;
QT_END_NAMESPACE

namespace Sonde::ClickPoint {

/// @brief A point in @p object's own coordinates where a click activates it, or
///        std::nullopt to click its centre.
using Resolver = std::function<std::optional<QPointF>(QObject *object)>;

/// @brief Adds a resolver; the first that answers wins.
SONDE_GUI_EXPORT void addResolver(Resolver resolver);

/// @brief Where to click @p object, in its own coordinates, if not at its centre.
SONDE_GUI_EXPORT std::optional<QPointF> forObject(QObject *object);

} // namespace Sonde::ClickPoint
