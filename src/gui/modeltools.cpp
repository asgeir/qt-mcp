/// @file modeltools.cpp
/// @brief The model_read / model_locate tools: the data in item models, and where cells are shown.

#include <sonde/guiintegration.h>
#include <sonde/guitools.h>
#include <sonde/objecttree.h>
#include <sonde/schema.h>

#include <QtCore/QAbstractItemModel>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtGui/QWindow>

#include <algorithm>
#include <array>

namespace Sonde {

using namespace ObjectTree;

namespace {

/// @brief Default and largest number of rows model_read returns.
constexpr int kDefaultRows = 50;
constexpr int kMaxRows = 500; ///< See kDefaultRows.
/// @brief Most columns model_read returns.
constexpr int kMaxColumns = 50;
/// @brief Most rows a 'find' search looks at.
constexpr int kMaxSearchedRows = 100000;
/// @brief Longest text shown for one cell in the text form (JSON has it all).
constexpr qsizetype kMaxCellText = 80;

/// @brief The built-in roles, by the names the tool accepts.
const std::array<std::pair<QLatin1StringView, int>, 8> &standardRoles()
{
    static const std::array<std::pair<QLatin1StringView, int>, 8> roles{ {
            { QLatin1StringView("display"), Qt::DisplayRole },
            { QLatin1StringView("edit"), Qt::EditRole },
            { QLatin1StringView("toolTip"), Qt::ToolTipRole },
            { QLatin1StringView("statusTip"), Qt::StatusTipRole },
            { QLatin1StringView("whatsThis"), Qt::WhatsThisRole },
            { QLatin1StringView("checkState"), Qt::CheckStateRole },
            { QLatin1StringView("decoration"), Qt::DecorationRole },
            { QLatin1StringView("textAlignment"), Qt::TextAlignmentRole },
    } };
    return roles;
}

/// @brief A role (built-in or from the model's roleNames()), and its name.
struct Role
{
    int role; ///< Role number.
    QString name; ///< Its name in the output.
};

/// @brief The role called @p name (built-in or one of @p names), or -1.
int roleByName(const QString &name, const QHash<int, QByteArray> &names)
{
    for (const auto &[n, value] : standardRoles()) {
        if (name == n)
            return value;
    }
    for (auto it = names.cbegin(); it != names.cend(); ++it) {
        if (QString::fromUtf8(it.value()) == name)
            return it.key();
    }
    return -1;
}

/// @brief Every role name the tool accepts for a model with @p names, for error messages.
QString knownRoles(const QHash<int, QByteArray> &names)
{
    QStringList known;
    for (const auto &[n, value] : standardRoles())
        known << n;
    for (const QByteArray &n : names)
        known << QString::fromUtf8(n);
    known.removeDuplicates();
    return known.join(QStringLiteral(", "));
}

/// @brief The roles to read: those named in @p requested, or by default "display"
///        plus the model's own roles (those at Qt::UserRole and above, as QML models use).
std::optional<QList<Role>> rolesFor(const QAbstractItemModel *model, const QJsonArray &requested,
                                    QString *error)
{
    const QHash<int, QByteArray> names = model->roleNames();
    QList<Role> out;
    if (requested.isEmpty()) {
        out << Role{ Qt::DisplayRole, QStringLiteral("display") };
        for (auto it = names.cbegin(); it != names.cend(); ++it) {
            if (it.key() >= Qt::UserRole)
                out << Role{ it.key(), QString::fromUtf8(it.value()) };
        }
        std::sort(out.begin() + 1, out.end(),
                  [](const Role &a, const Role &b) { return a.role < b.role; });
        return out;
    }
    for (const auto &r : requested) {
        const QString name = r.toString();
        const int role = roleByName(name, names);
        if (role < 0) {
            *error = QStringLiteral("Unknown role '%1'. Roles: %2").arg(name, knownRoles(names));
            return std::nullopt;
        }
        out << Role{ role, name };
    }
    return out;
}

/// @brief A cell value as JSON; check states by name, decorations described rather than encoded.
QJsonValue cellJson(const QVariant &v, int role)
{
    if (!v.isValid())
        return QJsonValue::Null;
    if (role == Qt::CheckStateRole) {
        static const std::array<const char *, 3> states{ "unchecked", "partial", "checked" };
        const int s = v.toInt();
        return s >= 0 && s < 3
                ? QJsonValue(QString::fromLatin1(states.at(static_cast<std::size_t>(s))))
                : QJsonValue(s);
    }
    if (role == Qt::DecorationRole)
        return QStringLiteral("<%1>").arg(QString::fromLatin1(v.metaType().name()));
    return variantToJson(v);
}

/// @brief The model named by @p spec (a model, or a view or combo box showing one), with the
///        object it was found through. @return The model, or nullptr with @p error set.
QAbstractItemModel *resolveModel(const QString &spec, QObject **view, QString *error)
{
    const auto found = find(spec);
    if (!found) {
        *error = found.error().message;
        return nullptr;
    }
    QObject *o = *found;
    QAbstractItemModel *model = Gui::modelFor(o);
    if (!model) {
        *error = QStringLiteral("%1 is not an item model and shows none (for a Qt Quick view, the "
                                "model must be a "
                                "QAbstractItemModel, such as a C++ model or a QML ListModel, not a "
                                "JavaScript array, "
                                "a number or a list of objects; use qml_eval for those)")
                         .arg(describe(o));
        return nullptr;
    }
    *view = o;
    return model;
}

/// @brief The index that "parent" (a list of row numbers from the top, column 0 each) names.
std::optional<QModelIndex> parentIndex(const QAbstractItemModel *model, const QJsonArray &path,
                                       QString *error)
{
    QModelIndex parent;
    for (const auto &step : path) {
        const double row = step.toDouble(-1);
        if (row < 0 || row >= model->rowCount(parent)) {
            *error = QStringLiteral("parent: row %1 doesn't exist (there are %2 rows there)")
                             .arg(step.toVariant().toString())
                             .arg(model->rowCount(parent));
            return std::nullopt;
        }
        parent = model->index(static_cast<int>(row), 0, parent);
    }
    return parent;
}

/// @brief The cells of one row as JSON objects {role: value}.
QJsonArray rowCells(const QAbstractItemModel *model, int row, int columns,
                    const QModelIndex &parent, const QList<Role> &roles)
{
    QJsonArray cells;
    for (int c = 0; c < columns; ++c) {
        const QModelIndex index = model->index(row, c, parent);
        QJsonObject cell;
        for (const Role &r : roles) {
            const QJsonValue v = cellJson(model->data(index, r.role), r.role);
            if (!v.isNull())
                cell.insert(r.name, v);
        }
        cells.append(cell);
    }
    return cells;
}

/// @brief One cell for the text form: its display text, or its roles as name=value.
QString cellText(const QJsonObject &cell)
{
    QString text;
    if (cell.size() == 1 && cell.contains(QStringLiteral("display"))) {
        text = cell.value(QStringLiteral("display")).toVariant().toString();
    } else {
        QStringList parts;
        for (auto it = cell.begin(); it != cell.end(); ++it) {
            const QString v = it.value().isString()
                    ? it.value().toString()
                    : QString::fromUtf8(QJsonDocument(QJsonArray{ it.value() })
                                                .toJson(QJsonDocument::Compact))
                              .mid(1)
                              .chopped(1);
            parts << it.key() + QLatin1Char('=') + v;
        }
        text = parts.join(QStringLiteral(" "));
    }
    text.replace(QLatin1Char('\n'), QStringLiteral("\\n"));
    return text.size() > kMaxCellText ? text.left(kMaxCellText - 3) + QStringLiteral("...") : text;
}

/// @brief Whether any column of @p row shows @p text (case-insensitive, display role).
bool rowContains(const QAbstractItemModel *model, int row, int columns, const QModelIndex &parent,
                 const QString &text)
{
    for (int c = 0; c < columns; ++c) {
        if (model->data(model->index(row, c, parent), Qt::DisplayRole)
                    .toString()
                    .contains(text, Qt::CaseInsensitive))
            return true;
    }
    return false;
}

/// @brief The rows to show: from 'row' on, or those matching 'find'.
QList<int> selectRows(const QAbstractItemModel *model, const QJsonObject &args,
                      const QModelIndex &parent, int columns, bool *more)
{
    const int rowCount = model->rowCount(parent);
    const int limit = qBound(1, args.value(QStringLiteral("rows")).toInt(kDefaultRows), kMaxRows);
    const QString findText = args.value(QStringLiteral("find")).toString();
    QList<int> rows;
    *more = false;
    if (findText.isEmpty()) {
        const int first = qBound(0, args.value(QStringLiteral("row")).toInt(0), qMax(0, rowCount));
        for (int r = first; r < rowCount && rows.size() < limit; ++r)
            rows << r;
        *more = first + rows.size() < rowCount;
        return rows;
    }
    for (int r = 0; r < qMin(rowCount, kMaxSearchedRows); ++r) {
        if (!rowContains(model, r, columns, parent, findText))
            continue;
        if (rows.size() == limit) {
            *more = true;
            break;
        }
        rows << r;
    }
    return rows;
}

/// @brief The header labels of the first @p columns columns (empty if the model has none).
QJsonArray headerLabels(const QAbstractItemModel *model, int columns)
{
    QJsonArray headers;
    bool any = false;
    for (int c = 0; c < columns; ++c) {
        const QString h = model->headerData(c, Qt::Horizontal, Qt::DisplayRole).toString();
        any = any || !h.isEmpty();
        headers.append(h);
    }
    return any ? headers : QJsonArray{ };
}

/// @brief Whether @p model answers for a row's children with the rows at @p parent again.
///
/// Some flat models (Wireshark's packet list, for one) ignore the parent in rowCount() and
/// index(), which table and list views tolerate because they only ask about the root. Read
/// naively, every row of such a model has as many "children" as there are rows.
bool mirrorsItsLevel(const QAbstractItemModel *model, const QModelIndex &parent, int rowCount)
{
    if (rowCount < 1)
        return false;
    const QModelIndex first = model->index(0, 0, parent);
    if (!first.isValid() || model->rowCount(first) != rowCount)
        return false;
    const QModelIndex last = model->index(rowCount - 1, 0, parent);
    const QModelIndex firstChild = model->index(0, 0, first);
    const QModelIndex lastChild = model->index(rowCount - 1, 0, first);
    return firstChild.isValid() && lastChild.isValid()
            && model->data(firstChild) == model->data(first)
            && model->data(lastChild) == model->data(last);
}

/// @brief The model_read tool.
ToolResult modelRead(const QJsonObject &args)
{
    QString error;
    QObject *view = nullptr;
    const QAbstractItemModel *model =
            resolveModel(args.value(QStringLiteral("object")).toString(), &view, &error);
    if (!model)
        return ToolResult::error(error);
    const auto parent = parentIndex(model, args.value(QStringLiteral("parent")).toArray(), &error);
    const auto roles = parent
            ? rolesFor(model, args.value(QStringLiteral("roles")).toArray(), &error)
            : std::nullopt;
    if (!parent || !roles)
        return ToolResult::error(error);

    const int rowCount = model->rowCount(*parent);
    const int columnCount = model->columnCount(*parent);
    const int columns = qMin(columnCount, kMaxColumns);
    bool more = false;
    const QList<int> rows = selectRows(model, args, *parent, columns, &more);
    const QJsonArray headers = headerLabels(model, columns);

    QStringList lines{ QStringLiteral("%1: %2 row(s) x %3 column(s)%4")
                               .arg(describeBrief(model))
                               .arg(rowCount)
                               .arg(columnCount)
                               .arg(view != model
                                            ? QStringLiteral(", shown by ") + describeBrief(view)
                                            : QString()) };
    if (!headers.isEmpty()) {
        QStringList h;
        for (const auto &v : headers)
            h << v.toString();
        lines << QStringLiteral("columns: ") + h.join(QStringLiteral(" | "));
    }
    QJsonArray rowsJson;
    const bool flat = mirrorsItsLevel(model, *parent, rowCount);
    for (const int r : rows) {
        const QJsonArray cells = rowCells(model, r, columns, *parent, *roles);
        const int children = !flat && model->hasChildren(model->index(r, 0, *parent))
                ? model->rowCount(model->index(r, 0, *parent))
                : 0;
        QStringList texts;
        for (const auto &c : cells)
            texts << cellText(c.toObject());
        lines << QStringLiteral("%1: %2%3")
                         .arg(r)
                         .arg(texts.join(QStringLiteral(" | ")),
                              children ? QStringLiteral("  [+%1 child rows]").arg(children)
                                       : QString());
        QJsonObject row{ { QStringLiteral("row"), r }, { QStringLiteral("cells"), cells } };
        if (children)
            row.insert(QStringLiteral("children"), children);
        rowsJson.append(row);
    }
    if (rows.isEmpty()) {
        lines << (args.contains(QStringLiteral("find")) ? QStringLiteral("(no row matches)")
                                                        : QStringLiteral("(no rows)"));
    }
    if (more)
        lines << QStringLiteral("... more rows (use 'row' and 'rows' to page, or 'find')");
    if (columnCount > columns)
        lines << QStringLiteral("(only the first %1 columns are shown)").arg(columns);

    return ToolResult::text(lines.join(QLatin1Char('\n')))
            .setStructuredContent({ { QStringLiteral("model"), idFor(model) },
                                    { QStringLiteral("rowCount"), rowCount },
                                    { QStringLiteral("columnCount"), columnCount },
                                    { QStringLiteral("headers"), headers },
                                    { QStringLiteral("rows"), rowsJson },
                                    { QStringLiteral("more"), more } });
}

/// @brief The model_locate tool.
ToolResult modelLocate(const QJsonObject &args)
{
    QString error;
    QObject *view = nullptr;
    const QAbstractItemModel *model =
            resolveModel(args.value(QStringLiteral("object")).toString(), &view, &error);
    if (!model)
        return ToolResult::error(error);
    const auto parent = parentIndex(model, args.value(QStringLiteral("parent")).toArray(), &error);
    if (!parent)
        return ToolResult::error(error);
    const int row = args.value(QStringLiteral("row")).toInt(-1);
    const int column = args.value(QStringLiteral("column")).toInt(0);
    const QModelIndex index = model->index(row, column, *parent);
    if (!index.isValid()) {
        return ToolResult::error(
                QStringLiteral(
                        "There is no cell (%1, %2): the model has %3 row(s) and %4 column(s) there")
                        .arg(row)
                        .arg(column)
                        .arg(model->rowCount(*parent))
                        .arg(model->columnCount(*parent)));
    }
    if (view == model) {
        return ToolResult::error(
                QStringLiteral("%1 is a model; give the view that shows it").arg(describe(view)));
    }
    const auto where =
            Gui::cellGeometry(view, index,
                              args.value(QStringLiteral("scroll")).toBool(true) ? ScrollToCell::Yes
                                                                                : ScrollToCell::No);
    if (!where) {
        return ToolResult::error(
                QStringLiteral(
                        "Cell (%1, %2) is not shown by %3 (collapsed, filtered out, scrolled away "
                        "with scroll=false, or the view isn't visible)")
                        .arg(row)
                        .arg(column)
                        .arg(describe(view)));
    }
    const auto [window, rect] = *where;
    const QPointF c = rect.center();
    const QString windowId = idFor(window);
    return ToolResult::text(
                   QStringLiteral("Cell (%1, %2) \"%3\" is at (%4, %5) %6x%7 in %8. Click it with "
                                  "input_click {\"window\": \"%9\", \"x\": %10, \"y\": %11}.")
                           .arg(row)
                           .arg(column)
                           .arg(model->data(index).toString())
                           .arg(rect.x())
                           .arg(rect.y())
                           .arg(rect.width())
                           .arg(rect.height())
                           .arg(Gui::describeWindow(window), windowId)
                           .arg(c.x())
                           .arg(c.y()))
            .setStructuredContent({ { QStringLiteral("window"), windowId },
                                    { QStringLiteral("x"), rect.x() },
                                    { QStringLiteral("y"), rect.y() },
                                    { QStringLiteral("width"), rect.width() },
                                    { QStringLiteral("height"), rect.height() },
                                    { QStringLiteral("centerX"), c.x() },
                                    { QStringLiteral("centerY"), c.y() } });
}

/// @brief The "object" and "parent" properties shared by both tools.
QJsonObject commonProperties()
{
    return {
        { QStringLiteral("object"),
          Schema::property(JsonType::String,
                           QStringLiteral("Object spec of a view (item view, combo box, Qt Quick "
                                          "ListView, GridView or "
                                          "TableView) or of a model.")) },
        { QStringLiteral("parent"),
          Schema::arrayProperty(Schema::property(JsonType::Integer, QString()),
                                QStringLiteral("For trees: the row path to the parent, e.g. [2, 0] "
                                               "(default: the top level).")) },
    };
}

} // namespace

void installModelTools(Server &server)
{
    server.appendInstructions(
            QStringLiteral("Tables, lists, trees and combo boxes show item models, whose data is "
                           "not in object_inspect: read it with "
                           "model_read (on the view), and find where a cell is on screen with "
                           "model_locate before clicking it."));

    ToolDefinition read;
    read.name = QStringLiteral("model_read");
    read.title = QStringLiteral("Read an item model");
    read.description = QStringLiteral(
            "Read an item model, through the view that shows it or directly: row and column "
            "counts, headers, and a range of rows as text and JSON. Each cell gives its "
            "display text and the model's own roles, unless roles says otherwise. 'find' "
            "keeps the rows that contain it; for trees, 'parent' picks the rows under an "
            "item.");
    QJsonObject readProps = commonProperties();
    readProps.insert(QStringLiteral("row"),
                     Schema::property(JsonType::Integer, QStringLiteral("First row (default 0).")));
    readProps.insert(QStringLiteral("rows"),
                     Schema::property(JsonType::Integer,
                                      QStringLiteral("Rows to read (default %1, at most %2).")
                                              .arg(kDefaultRows)
                                              .arg(kMaxRows)));
    readProps.insert(
            QStringLiteral("roles"),
            Schema::arrayProperty(
                    Schema::property(JsonType::String, QString()),
                    QStringLiteral(
                            "Roles to read: display, edit, toolTip, checkState, decoration, ... or "
                            "the "
                            "model's own role names (default: display and the model's own).")));
    readProps.insert(QStringLiteral("find"),
                     Schema::property(JsonType::String,
                                      QStringLiteral("Only rows with this in some column's display "
                                                     "text (case-insensitive).")));
    read.inputSchema = Schema::object(readProps, { QStringLiteral("object") });
    read.annotations = QJsonObject{ { QStringLiteral("readOnlyHint"), true } };
    server.addTool(read, modelRead);

    ToolDefinition locate;
    locate.name = QStringLiteral("model_locate");
    locate.title = QStringLiteral("Locate a cell");
    locate.description = QStringLiteral(
            "Where a cell of a view is on screen, in window coordinates, for input_click and "
            "input_drag. Scrolls it into view first unless scroll is false. Works for widget "
            "item views and for Qt Quick ListView, GridView and TableView.");
    QJsonObject locateProps = commonProperties();
    locateProps.insert(QStringLiteral("row"),
                       Schema::property(JsonType::Integer, QStringLiteral("Row.")));
    locateProps.insert(QStringLiteral("column"),
                       Schema::property(JsonType::Integer, QStringLiteral("Column (default 0).")));
    locateProps.insert(
            QStringLiteral("scroll"),
            Schema::property(JsonType::Boolean,
                             QStringLiteral("Scroll it into view first (default true).")));
    locate.inputSchema =
            Schema::object(locateProps, { QStringLiteral("object"), QStringLiteral("row") });
    server.addTool(locate, modelLocate);
}

} // namespace Sonde
