#pragma once

/// @file modelargs_p.h
/// @brief Private: cells given as JSON for object_invoke's QModelIndex parameters
///        (design 0037). Sonde::Core doesn't know views, so the Gui library says
///        which model a view shows.

#include <sonde/expected.h>
#include <sonde/global.h>

#include <QtCore/QJsonValue>
#include <QtCore/QVariant>

#include <functional>
#include <optional>

QT_BEGIN_NAMESPACE
class QAbstractItemModel;
class QObject;
QT_END_NAMESPACE

namespace Sonde::ModelArgs {

/// @brief The item model an object is or shows, or nullptr.
using ModelResolver = std::function<QAbstractItemModel *(QObject *)>;

/// @brief Sets how object_invoke finds an object's model. Without one, only an
///        object that is a model itself takes cells.
SONDE_CORE_EXPORT void setModelResolver(ModelResolver resolver);

/// @brief Converts @p json, a cell `{"row": r, "column": c, "parent": [..]}`, to a
///        QModelIndex or QPersistentModelIndex of @p object's model, if @p type is one
///        of those.
/// @return std::nullopt if @p type isn't an index type or @p json isn't an object
///         (so the usual conversion applies); else the index, or a failure that
///         says why there is none.
SONDE_CORE_EXPORT std::optional<Expected<QVariant>>
cellArgument(QObject *object, const QJsonValue &json, QMetaType type);

} // namespace Sonde::ModelArgs
