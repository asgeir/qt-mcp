/// @file modelargs.cpp
/// @brief Cells given as JSON for object_invoke's QModelIndex parameters (design 0037).

#include "modelargs_p.h"

#include "threadcheck_p.h"

#include <QtCore/QAbstractItemModel>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QPersistentModelIndex>

#include <cmath>
#include <limits>

namespace Sonde::ModelArgs {

namespace {

/// @brief The resolver the Gui library set, if any.
ModelResolver &resolver()
{
    static ModelResolver r;
    return r;
}

/// @brief Whether @p v is a whole number from 0 to INT_MAX, written to @p out.
bool index(const QJsonValue &v, int *out)
{
    const double d = v.toDouble(-1);
    if (!v.isDouble() || d < 0 || d > std::numeric_limits<int>::max() || d != std::floor(d))
        return false;
    *out = static_cast<int>(d);
    return true;
}

} // namespace

void setModelResolver(ModelResolver r)
{
    resolver() = std::move(r);
}

std::optional<Expected<QVariant>> cellArgument(QObject *object, const QJsonValue &json,
                                               QMetaType type)
{
    const bool persistent = type == QMetaType::fromType<QPersistentModelIndex>();
    if ((type != QMetaType::fromType<QModelIndex>() && !persistent) || !json.isObject())
        return std::nullopt;
    SONDE_CHECK_GUI_THREAD();
    const QAbstractItemModel *model = qobject_cast<QAbstractItemModel *>(object);
    if (!model && resolver())
        model = resolver()(object);
    if (!model) {
        return failure(
                QStringLiteral("A cell needs a view or a model, and this object shows none"));
    }

    const QJsonObject cell = json.toObject();
    int row = 0;
    int column = 0;
    if (!index(cell.value(QStringLiteral("row")), &row))
        return failure(QStringLiteral("A cell needs a 'row': a whole number from 0"));
    if (cell.contains(QStringLiteral("column"))
        && !index(cell.value(QStringLiteral("column")), &column))
        return failure(QStringLiteral("A cell's 'column' is a whole number from 0"));

    QModelIndex parent;
    QString path;
    for (const auto &step : cell.value(QStringLiteral("parent")).toArray()) {
        int r = 0;
        if (!index(step, &r) || r >= model->rowCount(parent)) {
            return failure(QStringLiteral("The parent path has no row %1 under %2")
                                   .arg(step.toVariant().toString(),
                                        path.isEmpty() ? QStringLiteral("the top level")
                                                       : QStringLiteral("[") + path + u']'));
        }
        parent = model->index(r, 0, parent);
        path += (path.isEmpty() ? QString() : QStringLiteral(", ")) + QString::number(r);
    }
    const int rows = model->rowCount(parent);
    const int columns = model->columnCount(parent);
    if (row >= rows || column >= columns) {
        return failure(QStringLiteral("Cell (%1, %2) is outside the model: %3 row(s) x %4 "
                                      "column(s)%5")
                               .arg(row)
                               .arg(column)
                               .arg(rows)
                               .arg(columns)
                               .arg(path.isEmpty() ? QString()
                                                   : QStringLiteral(" under [") + path + u']'));
    }
    const QModelIndex at = model->index(row, column, parent);
    if (persistent)
        return QVariant::fromValue(QPersistentModelIndex(at));
    return QVariant::fromValue(at);
}

} // namespace Sonde::ModelArgs
