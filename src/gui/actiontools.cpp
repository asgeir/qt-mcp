/// @file actiontools.cpp
/// @brief The list_actions tool: the application's commands (QAction, Qt Quick Controls Action).

#include <qtmcp/guiintegration.h>
#include <qtmcp/guitools.h>
#include <qtmcp/objecttree.h>
#include <qtmcp/schema.h>

#include <QtCore/QJsonArray>
#include <QtCore/QSet>
#include <QtGui/QAction>
#include <QtGui/QKeySequence>
#include <QtGui/QWindow>

namespace QtMcp {

using namespace ObjectTree;

namespace {

/// @brief Most objects list_actions visits (a guard against huge trees).
constexpr int kMaxVisited = 50000;

/// @brief Most actions listed.
constexpr qsizetype kMaxListed = 500;

/// @brief @p text without mnemonic markers: "&Save" -> "Save", "R&&D" -> "R&D".
QString withoutMnemonic(QString text)
{
    text.replace(QStringLiteral("&&"), QStringLiteral("\x01"));
    text.remove(QLatin1Char('&'));
    text.replace(QStringLiteral("\x01"), QStringLiteral("&"));
    return text;
}

/// @brief A property of @p o as a string ("" if it has none).
QString stringProperty(const QObject *o, const char *name)
{
    const QVariant v = o->property(name);
    if (v.metaType() == QMetaType::fromType<QKeySequence>())
        return v.value<QKeySequence>().toString(QKeySequence::PortableText);
    return v.toString();
}

/// @brief A boolean property of @p o, or @p fallback if it has none.
bool boolProperty(const QObject *o, const char *name, bool fallback)
{
    const QVariant v = o->property(name);
    return v.isValid() ? v.toBool() : fallback;
}

/// @brief Whether @p o is an action this tool lists: a QAction (not a separator) or a
///        Qt Quick Controls Action (found by class name, so Quick needn't be linked).
bool isAction(const QObject *o)
{
    if (const auto *a = qobject_cast<const QAction *>(o))
        return !a->isSeparator();
    return o->inherits("QQuickAction");
}

/// @brief Every object reachable from the roots, hidden ones included, in breadth-first order.
///
/// Follows plain QObject children as well as the object tree's: Qt Quick's tree
/// shows only visual children (QQuickItem::childItems()), but an Action declared
/// inside an Item is a plain child of it.
QObjectList allObjects()
{
    QObjectList out;
    QSet<QObject *> seen;
    QObjectList queue = roots();
    for (qsizetype i = 0; i < queue.size() && out.size() < kMaxVisited; ++i) {
        QObject *o = queue.at(i);
        if (seen.contains(o))
            continue;
        seen.insert(o);
        out << o;
        queue << children(o) << o->children();
    }
    return out;
}

/// @brief Where @p action is shown: "File > Recent" for menus (from the menus' titles),
///        "toolbar mainToolBar" for tool bars, comma-separated if more than one.
QString location(const QAction *action)
{
    QStringList places;
    const QObjectList associated = action->associatedObjects();
    for (const QObject *o : associated) {
        if (o->inherits("QMenu")) {
            QStringList titles;
            for (const QObject *m = o; m && m->inherits("QMenu"); m = m->parent())
                titles.prepend(withoutMnemonic(stringProperty(m, "title")));
            places << titles.join(QStringLiteral(" > "));
        } else if (o->inherits("QToolBar")) {
            const QString name =
                    o->objectName().isEmpty() ? stringProperty(o, "windowTitle") : o->objectName();
            places << QStringLiteral("toolbar %1").arg(name).trimmed();
        }
    }
    places.removeDuplicates();
    return places.join(QStringLiteral(", "));
}

/// @brief Whether @p action is a menu's own entry (QMenu::menuAction(), which opens the menu):
///        QMenu creates it as its own child, with its title as the text. (Checked by class name
///        and property, so the Gui library needn't link Widgets.)
bool isMenuEntry(const QAction *action)
{
    const QObject *parent = action->parent();
    return parent && parent->inherits("QMenu") && stringProperty(parent, "title") == action->text();
}

/// @brief The window @p o belongs to: the first of its parents that is, or is shown
///        in, a window (a closed menu isn't, but its menu bar is), or nullptr.
QWindow *windowOf(QObject *o)
{
    for (QObject *p = o; p; p = p->parent()) {
        if (auto *w = qobject_cast<QWindow *>(p))
            return w;
        QWindow *w = nullptr;
        QRectF rect;
        if (Gui::objectGeometry(p, &w, &rect) && w)
            return w;
    }
    return nullptr;
}

/// @brief One list_actions entry: a text line and its JSON.
struct Entry
{
    QString line; ///< "@0x.. QAction#save "Save"  Ctrl+S  [File]".
    QJsonObject json; ///< The same as structured content.
};

/// @brief The entry for @p o.
Entry describeAction(QObject *o)
{
    const auto *action = qobject_cast<const QAction *>(o);
    const QString text = withoutMnemonic(stringProperty(o, "text"));
    const QString shortcut = stringProperty(o, "shortcut");
    const QString where = action ? location(action) : QString();
    const bool enabled = boolProperty(o, "enabled", true);
    const bool visible = boolProperty(o, "visible", true);
    const bool checkable = boolProperty(o, "checkable", false);
    const bool checked = boolProperty(o, "checked", false);

    QString line = describeBrief(o) + QStringLiteral(" \"%1\"").arg(text);
    if (!shortcut.isEmpty())
        line += QStringLiteral("  ") + shortcut;
    if (!where.isEmpty())
        line += QStringLiteral("  [%1]").arg(where);
    if (checkable)
        line += checked ? QStringLiteral(" (checked)") : QStringLiteral(" (unchecked)");
    if (!enabled)
        line += QStringLiteral(" (disabled)");
    if (!visible)
        line += QStringLiteral(" (hidden)");

    QJsonObject json{ { QStringLiteral("id"), idFor(o) },
                      { QStringLiteral("class"),
                        QString::fromLatin1(o->metaObject()->className()) },
                      { QStringLiteral("text"), text },
                      { QStringLiteral("enabled"), enabled },
                      { QStringLiteral("visible"), visible } };
    if (!o->objectName().isEmpty())
        json.insert(QStringLiteral("objectName"), o->objectName());
    if (!shortcut.isEmpty())
        json.insert(QStringLiteral("shortcut"), shortcut);
    if (!where.isEmpty())
        json.insert(QStringLiteral("location"), where);
    if (checkable)
        json.insert(QStringLiteral("checked"), checked);
    return { line, json };
}

/// @brief Whether @p o passes the "window" and "text" filters.
bool matches(QObject *o, const QWindow *window, const QString &text)
{
    if (!text.isEmpty()
        && !withoutMnemonic(stringProperty(o, "text")).contains(text, Qt::CaseInsensitive))
        return false;
    return !window || windowOf(o) == window;
}

/// @brief The list_actions tool.
ToolResult listActions(const QJsonObject &args)
{
    const QWindow *window = nullptr;
    if (args.contains(QStringLiteral("window"))) {
        QString error;
        window = Gui::findWindow(args.value(QStringLiteral("window")).toString(), &error);
        if (!window)
            return ToolResult::error(error);
    }
    const QString text = args.value(QStringLiteral("text")).toString();

    QStringList lines;
    QJsonArray list;
    qsizetype found = 0;
    for (QObject *o : allObjects()) {
        if (!isAction(o) || !matches(o, window, text))
            continue;
        if (const auto *a = qobject_cast<const QAction *>(o); a && isMenuEntry(a))
            continue;
        if (stringProperty(o, "text").isEmpty() && stringProperty(o, "shortcut").isEmpty())
            continue; // nothing to call it by, e.g. an untitled tool bar's toggleViewAction()
        if (++found > kMaxListed)
            continue;
        const Entry e = describeAction(o);
        lines << e.line;
        list.append(e.json);
    }
    QString out = lines.isEmpty() ? QStringLiteral("No actions found (only actions owned by "
                                                   "objects in the object tree are listed).")
                                  : lines.join(QLatin1Char('\n'));
    if (found > kMaxListed) {
        out += QStringLiteral("\n... %1 more (filter with 'text' or 'window')")
                       .arg(found - kMaxListed);
    }
    return ToolResult::text(out).setStructuredContent({ { QStringLiteral("actions"), list } });
}

} // namespace

void installActionTools(Server &server)
{
    server.appendInstructions(
            QStringLiteral("Menu, toolbar and shortcut commands are actions (QAction, or Action in "
                           "Qt Quick Controls): list_actions "
                           "lists them with their menu path, shortcut and state. Run one with "
                           "object_invoke {object: <id>, method: "
                           "'trigger'}, or with key_press and its shortcut; click through the "
                           "menus instead when the menus themselves "
                           "are what you are testing."));
    ToolDefinition def;
    def.name = QStringLiteral("list_actions");
    def.title = QStringLiteral("List actions");
    def.description =
            QStringLiteral("List the application's commands: every QAction (and Qt Quick Controls "
                           "Action) owned by an object in the "
                           "object tree, including those in closed menus, as '@id Class#name "
                           "\"text\"  shortcut  [Menu > Submenu] "
                           "(checked) (disabled)'. Separators, the entries that open menus, and "
                           "actions with neither text nor "
                           "shortcut are left out. To run one: object_invoke with "
                           "method 'trigger' (it runs the command without opening the menu, and "
                           "does nothing if the action is "
                           "disabled), or key_press with its shortcut (which goes through Qt's "
                           "shortcut handling). Read the text "
                           "before triggering anything that deletes, quits or overwrites.");
    def.inputSchema = Schema::object({
            { QStringLiteral("text"),
              Schema::property(
                      "string",
                      QStringLiteral(
                              "Only actions whose text contains this (case-insensitive).")) },
            { QStringLiteral("window"),
              Schema::property("string",
                               QStringLiteral("Only actions belonging to this window (id, title or "
                                              "objectName).")) },
    });
    def.annotations = QJsonObject{ { QStringLiteral("readOnlyHint"), true } };
    server.addTool(def, listActions);
}

} // namespace QtMcp
