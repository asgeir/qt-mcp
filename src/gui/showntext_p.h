#pragma once

/// @file showntext_p.h
/// @brief Private: where an object draws text, for layout_overflow's overlaps (design 0042).
///        Sonde::Gui doesn't know labels or Text items, so the integrations say.

#include <sonde/sonde_gui_export.h>

#include <QtCore/QRectF>

#include <functional>
#include <optional>

QT_BEGIN_NAMESPACE
class QObject;
QT_END_NAMESPACE

namespace Sonde::ShownText {

/// @brief Where @p object draws text, in its window's coordinates (as objectGeometry()
///        gives them), or std::nullopt if it shows no text: not a text item, empty, or
///        transparent.
using Resolver = std::function<std::optional<QRectF>(QObject *object)>;

/// @brief Adds a resolver; the first that answers wins.
SONDE_GUI_EXPORT void addResolver(Resolver resolver);

/// @brief Where @p object draws text, if it shows any.
SONDE_GUI_EXPORT std::optional<QRectF> forObject(QObject *object);

} // namespace Sonde::ShownText
