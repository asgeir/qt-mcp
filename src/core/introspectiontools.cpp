/// @file introspectiontools.cpp
/// @brief The object_tree / object_inspect / object_set / object_invoke tools.

#include "modelargs_p.h"
#include "server_p.h"

#include <sonde/introspectiontools.h>
#include <sonde/objecttree.h>
#include <sonde/schema.h>

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QMetaMethod>
#include <QtCore/QMetaProperty>
#include <QtCore/QProperty>
#include <QtCore/QSet>

#include <algorithm>
#include <array>
#include <cstddef>

namespace Sonde {

using namespace ObjectTree;

namespace {

/// @brief Most arguments object_invoke passes (QMetaMethod::invoke's limit).
constexpr qsizetype kMaxInvokeArguments = 10;

/// @brief Whether @p o has a false "visible" property.
bool isHidden(const QObject *o)
{
    const int vis = o->metaObject()->indexOfProperty("visible");
    return vis >= 0 && !o->metaObject()->property(vis).read(o).toBool();
}

/// @brief Resolves the "object" argument, or explains why it can't.
QObject *argumentObject(const QJsonObject &args, QString *error)
{
    const auto o = find(args.value(QStringLiteral("object")).toString());
    if (!o) {
        *error = o.error().message;
        return nullptr;
    }
    return *o;
}

// --- object_tree ---------------------------------------------------------

/// @brief Prints an object tree as indented describe() lines, with the
///        object_tree tool's limits and filters.
class TreePrinter
{
public:
    /// @brief Reads the depth, maxNodes, visibleOnly and className arguments.
    ///
    /// A className search looks in hidden subtrees too unless visibleOnly is
    /// given: a closed menu is hidden, but its actions are what such a search
    /// is usually for.
    explicit TreePrinter(const QJsonObject &args)
        : m_maxDepth(qBound(0, args.value(QStringLiteral("depth")).toInt(8), 64)),
          m_maxNodes(qBound(1, args.value(QStringLiteral("maxNodes")).toInt(500), 20000)),
          m_className(args.value(QStringLiteral("className")).toString()),
          m_visibleOnly(args.value(QStringLiteral("visibleOnly")).toBool(m_className.isEmpty()))
    {
    }

    /// @brief Prints @p o and its descendants.
    void visit(QObject *o, int depth, int indent)
    {
        if (m_truncated || m_seen.contains(o))
            return;
        m_seen.insert(o);
        if (m_visibleOnly && isHidden(o)) {
            noteHidden(o);
            return;
        }
        const bool print = m_className.isEmpty() || isOfClass(o, m_className);
        if (print && !addLine(o, indent))
            return;
        const QObjectList kids = children(o);
        if (depth >= m_maxDepth) {
            if (!kids.isEmpty() && print)
                m_lines.last() += QStringLiteral(" [+%1 children]").arg(kids.size());
            return;
        }
        // With className, depth counts printed levels: QML trees are deep, and the
        // objects searched for are often well below the default depth.
        const int childDepth = print ? depth + 1 : depth;
        // Without className, actions are counted on one line, not listed: a main
        // window can have hundreds, and action_list lists them (design 0037).
        qsizetype actions = 0;
        for (QObject *child : kids) {
            if (m_className.isEmpty() && child->inherits("QAction")) {
                ++actions;
            } else {
                visit(child, childDepth, print ? indent + 1 : indent);
            }
        }
        if (actions > 0 && !m_truncated && print) {
            addText(QStringLiteral("%1 QAction children: action_list lists them").arg(actions),
                    indent + 1);
        }
    }

    /// @brief The printed tree, with notes about truncation and hidden objects.
    QString text() const
    {
        QString text = m_lines.join(QLatin1Char('\n'));
        if (m_truncated) {
            text += QStringLiteral("\n... truncated at %1 lines (use root/depth/maxNodes)")
                            .arg(m_maxNodes);
        }
        if (!m_hidden.isEmpty()) {
            QStringList shown;
            for (qsizetype i = 0; i < qMin(m_hidden.size(), kHiddenListed); ++i)
                shown << m_hidden.at(i).text;
            if (m_hidden.size() > kHiddenListed)
                shown << QStringLiteral("%1 more").arg(m_hidden.size() - kHiddenListed);
            text += QStringLiteral("\n(%1 hidden subtree(s) omitted: %2. Pass visibleOnly=false, "
                                   "or root=<id>, "
                                   "to include them)")
                            .arg(m_hidden.size())
                            .arg(shown.join(QStringLiteral("; ")));
        }
        return text;
    }

private:
    /// @brief Hidden subtrees named in the note; the rest are counted.
    static constexpr qsizetype kHiddenListed = 8;
    /// @brief Most objects counted inside one hidden subtree.
    static constexpr int kMaxCounted = 10000;

    /// @brief Records hidden subtree @p o for the note, with what it holds, e.g.
    ///        `@0x.. QMenu title="&File" (hidden): 3 objects, 3 QAction`.
    void noteHidden(QObject *o)
    {
        int objects = 0;
        int actions = 0;
        QObjectList pending = children(o);
        while (!pending.isEmpty() && objects < kMaxCounted) {
            QObject *c = pending.takeLast();
            ++objects;
            if (c->inherits("QAction"))
                ++actions;
            pending << children(c);
        }
        QString note = describe(o);
        if (objects > 0) {
            note += QStringLiteral(": %1 object(s)").arg(objects);
            if (actions > 0)
                note += QStringLiteral(", %1 QAction").arg(actions);
        }
        // Subtrees with actions in them (closed menus) are listed first: they are usually what matters.
        const auto pos = std::find_if(m_hidden.begin(), m_hidden.end(),
                                      [](const HiddenNote &h) { return h.actions == 0; });
        m_hidden.insert(actions > 0 ? pos : m_hidden.end(), { note, actions });
    }

    /// @brief One hidden subtree in the note.
    struct HiddenNote
    {
        QString text; ///< describe() and what it holds.
        int actions; ///< QActions inside.
    };

    /// @brief Appends the line for @p o. @return False once the line limit is reached.
    bool addLine(const QObject *o, int indent) { return addText(describe(o), indent); }

    /// @brief Appends @p line, indented. @return False once the line limit is reached.
    bool addText(const QString &line, int indent)
    {
        if (m_lines.size() >= m_maxNodes) {
            m_truncated = true;
            return false;
        }
        m_lines << QString(static_cast<qsizetype>(indent) * 2, QLatin1Char(' ')) + line;
        return true;
    }

    int m_maxDepth; ///< Deepest level printed.
    int m_maxNodes; ///< Most lines printed.
    QString m_className; ///< Only print objects of this class or inheriting it (empty: all).
    bool m_visibleOnly; ///< Skip hidden subtrees.
    QStringList m_lines; ///< Output so far.
    QSet<QObject *> m_seen; ///< Visited objects (guards against cycles in custom trees).
    QList<HiddenNote> m_hidden; ///< The hidden subtrees left out, those with actions first.
    bool m_truncated = false; ///< Whether m_maxNodes was reached.
};

/// @brief The object_tree tool.
ToolResult objectTree(const QJsonObject &args)
{
    QObjectList start;
    if (args.contains(QStringLiteral("root"))) {
        const auto root = find(args.value(QStringLiteral("root")).toString());
        if (!root)
            return ToolResult::error(root.error().message);
        start << *root;
    } else {
        start = roots();
    }
    TreePrinter printer(args);
    for (QObject *r : std::as_const(start))
        printer.visit(r, 0, 0);
    return ToolResult::text(printer.text());
}

/// @brief Registers object_tree.
void installObjectTree(Server &server)
{
    ToolDefinition def;
    def.name = QStringLiteral("object_tree");
    def.title = QStringLiteral("Object tree");
    def.description = QStringLiteral(
            "The QObject tree, as indented lines '@id Class#objectName text=\"...\"', from the "
            "top-level windows and the application object, or from root. Hidden subtrees (closed "
            "menus, dialogs) are skipped unless visibleOnly is false, and listed at the end.");
    def.inputSchema = Schema::object({
            { QStringLiteral("root"),
              Schema::property(JsonType::String,
                               QStringLiteral("Object spec to start from (optional).")) },
            { QStringLiteral("depth"),
              Schema::property(
                      JsonType::Integer,
                      QStringLiteral(
                              "Most levels (default 8; with className, only matches count).")) },
            { QStringLiteral("maxNodes"),
              Schema::property(JsonType::Integer, QStringLiteral("Most lines (default 500).")) },
            { QStringLiteral("visibleOnly"),
              Schema::property(JsonType::Boolean,
                               QStringLiteral("Skip hidden objects and what is below them (default "
                                              "true, but false with "
                                              "className).")) },
            { QStringLiteral("className"),
              Schema::property(JsonType::String,
                               QStringLiteral("Only objects of this class or a subclass, e.g. "
                                              "'QAction', or of a type written "
                                              "in QML, e.g. 'ControlPanel'.")) },
    });
    def.annotations = QJsonObject{ { QStringLiteral("readOnlyHint"), true } };
    server.addTool(def, objectTree);
}

// --- object_inspect ------------------------------------------------------

/// @brief Whether property @p p of @p o is BINDABLE and has a binding now.
bool hasBinding(const QMetaProperty &p, QObject *o)
{
    return p.isBindable() && p.bindable(o).hasBinding();
}

/// @brief "  name: Type = value" lines for the static and dynamic properties of @p o
///        whose names contain @p filter (ignoring case; empty keeps them all).
///
/// A BINDABLE property with a binding is marked "(bound)". Properties declared
/// in QML aren't BINDABLE (the QML engine keeps their bindings itself); the
/// qml_binding tool covers those.
QStringList propertyLines(QObject *o, const QString &filter)
{
    QStringList out;
    const QMetaObject *mo = o->metaObject();
    const auto wanted = [&filter](const char *name) {
        return QLatin1StringView(name).contains(filter, Qt::CaseInsensitive);
    };
    for (int i = 0; i < mo->propertyCount(); ++i) {
        const QMetaProperty p = mo->property(i);
        if (!wanted(p.name()))
            continue;
        QString value = jsonText(variantToJson(p.read(o)));
        if (value.size() > 200)
            value = value.left(197) + QStringLiteral("...");
        out << QStringLiteral("  %1: %2 = %3%4%5")
                        .arg(QString::fromLatin1(p.name()), QString::fromLatin1(p.typeName()),
                             value, p.isWritable() ? QString() : QStringLiteral(" (read-only)"),
                             hasBinding(p, o) ? QStringLiteral(" (bound)") : QString());
    }
    const auto dynamicNames = o->dynamicPropertyNames();
    for (const QByteArray &name : dynamicNames) {
        if (name.startsWith("_q_") || !wanted(name.constData()))
            continue;
        out << QStringLiteral("  %1 (dynamic) = %2")
                        .arg(QString::fromLatin1(name),
                             jsonText(variantToJson(o->property(name.constData()))));
    }
    return out;
}

/// @brief The "signals:", "slots:" and "invokables:" sections for @p mo (QObject's own
///        methods omitted), with only the methods whose names contain @p filter.
QStringList methodLines(const QMetaObject *mo, const QString &filter)
{
    QStringList sigList;
    QStringList slotList;
    QStringList invokables;
    for (int i = QObject::staticMetaObject.methodCount(); i < mo->methodCount(); ++i) {
        const QMetaMethod m = mo->method(i);
        if (m.access() == QMetaMethod::Private || m.name().startsWith("_q_")
            || !QLatin1StringView(m.name()).contains(filter, Qt::CaseInsensitive))
            continue;
        const QString sig = QString::fromLatin1(m.typeName()) + QLatin1Char(' ')
                + QString::fromLatin1(m.methodSignature());
        switch (m.methodType()) {
        case QMetaMethod::Signal:
            sigList << sig;
            break;
        case QMetaMethod::Slot:
            slotList << sig;
            break;
        case QMetaMethod::Method:
            invokables << sig;
            break;
        default:
            break;
        }
    }
    QStringList out;
    const std::array<std::pair<QString, const QStringList *>, 3> sections{
        { { QStringLiteral("signals:"), &sigList },
          { QStringLiteral("slots:"), &slotList },
          { QStringLiteral("invokables:"), &invokables } }
    };
    for (const auto &[title, list] : sections) {
        if (!list->isEmpty())
            out << QString() << title << QStringLiteral("  ") + list->join(QStringLiteral("\n  "));
    }
    return out;
}

/// @brief The object_inspect tool.
ToolResult objectInspect(const QJsonObject &args)
{
    QString error;
    QObject *o = argumentObject(args, &error);
    if (!o)
        return ToolResult::error(error);

    QStringList chain;
    for (const QMetaObject *mo = o->metaObject(); mo; mo = mo->superClass())
        chain << QString::fromLatin1(mo->className());

    QStringList out{ describe(o),
                     QStringLiteral("inherits: ") + chain.join(QStringLiteral(" > ")) };
    if (const QObject *p = o->parent())
        out << QStringLiteral("parent: ") + describe(p);
    out << QStringLiteral("children: %1").arg(children(o).size());
    out << inspectLines(o);
    const QString filter = args.value(QStringLiteral("filter")).toString();
    const QStringList properties = propertyLines(o, filter);
    const QStringList methods = args.value(QStringLiteral("methods")).toBool(true)
            ? methodLines(o->metaObject(), filter)
            : QStringList();
    if (!filter.isEmpty() && properties.isEmpty() && methods.isEmpty()) {
        out << QString() << QStringLiteral("No property or method name contains '%1'.").arg(filter);
    } else {
        if (!properties.isEmpty() || filter.isEmpty())
            out << QString() << QStringLiteral("properties:") << properties;
        out << methods;
    }
    return ToolResult::text(out.join(QLatin1Char('\n')));
}

/// @brief Registers object_inspect.
void installObjectInspect(Server &server)
{
    ToolDefinition def;
    def.name = QStringLiteral("object_inspect");
    def.title = QStringLiteral("Inspect object");
    def.description =
            QStringLiteral("An object's class hierarchy, properties with their values, signals, "
                           "slots and invokable methods. A BINDABLE C++ property set by a binding "
                           "is marked (bound); for properties declared in QML, use qml_binding.");
    def.inputSchema = Schema::object(
            {
                    { QStringLiteral("object"),
                      Schema::property(JsonType::String, QStringLiteral("Object spec.")) },
                    { QStringLiteral("methods"),
                      Schema::property(
                              JsonType::Boolean,
                              QStringLiteral(
                                      "Include signals, slots and invokables (default true).")) },
                    { QStringLiteral("filter"),
                      Schema::property(JsonType::String,
                                       QStringLiteral("Only names containing this, any case.")) },
            },
            { QStringLiteral("object") });
    def.annotations = QJsonObject{ { QStringLiteral("readOnlyHint"), true } };
    server.addTool(def, objectInspect);
}

// --- object_set -------------------------------------------------

/// @brief The object_set tool.
ToolResult objectSetProperty(const QJsonObject &args)
{
    QString error;
    QObject *o = argumentObject(args, &error);
    if (!o)
        return ToolResult::error(error);
    const QByteArray name = args.value(QStringLiteral("property")).toString().toLatin1();
    const QJsonValue value = args.value(QStringLiteral("value"));
    const int idx = o->metaObject()->indexOfProperty(name.constData());
    if (idx < 0) {
        o->setProperty(name.constData(), value.toVariant()); // dynamic property
    } else {
        const QMetaProperty p = o->metaObject()->property(idx);
        if (!p.isWritable()) {
            return ToolResult::error(
                    QStringLiteral("Property '%1' is read-only").arg(QString::fromLatin1(name)));
        }
        const auto v = jsonToVariant(value, p.metaType());
        if (!v)
            return ToolResult::error(v.error().message);
        if (!p.write(o, *v)) {
            return ToolResult::error(
                    QStringLiteral("Writing property '%1' failed").arg(QString::fromLatin1(name)));
        }
    }
    return ToolResult::text(QStringLiteral("%1.%2 = %3")
                                    .arg(describe(o), QString::fromLatin1(name),
                                         jsonText(variantToJson(o->property(name.constData())))));
}

/// @brief Registers object_set.
void installObjectSetProperty(Server &server)
{
    ToolDefinition def;
    def.name = QStringLiteral("object_set");
    def.title = QStringLiteral("Set property");
    def.description = QStringLiteral(
            "Set a property of an object. The value is JSON: a number, string or boolean, an enum "
            "key name, {x, y, width, height} for geometry, or an object spec for a QObject* "
            "property. An unknown name creates a dynamic property.");
    def.inputSchema = Schema::object(
            {
                    { QStringLiteral("object"),
                      Schema::property(JsonType::String, QStringLiteral("Object spec.")) },
                    { QStringLiteral("property"),
                      Schema::property(JsonType::String, QStringLiteral("Property name.")) },
                    { QStringLiteral("value"),
                      Schema::anyProperty(QStringLiteral("New value (any JSON type).")) },
            },
            { QStringLiteral("object"), QStringLiteral("property"), QStringLiteral("value") });
    def.annotations = QJsonObject{ { QStringLiteral("destructiveHint"), false } };
    server.addTool(def, objectSetProperty);
}

// --- object_invoke -------------------------------------------------------

/// @brief Converts @p callArgs to @p m's parameter types and invokes it on @p o.
/// @return The tool result, or std::nullopt if the arguments don't fit this
///         overload (with @p conversionError set), so the caller tries the next.
std::optional<ToolResult> tryInvoke(QObject *o, const QMetaMethod &m, const QJsonArray &callArgs,
                                    QString *conversionError)
{
    QList<QVariant> values;
    QList<QByteArray> typeNames;
    for (int a = 0; a < m.parameterCount(); ++a) {
        // A cell, {"row": r, ...}, for a QModelIndex (design 0037); else the usual conversion.
        auto cell = ModelArgs::cellArgument(o, callArgs.at(a), m.parameterMetaType(a));
        auto v = cell ? *std::move(cell) : jsonToVariant(callArgs.at(a), m.parameterMetaType(a));
        if (!v) {
            *conversionError = v.error().message;
            return std::nullopt;
        }
        values << *std::move(v);
        typeNames << m.parameterTypeName(a);
    }

    std::array<QGenericArgument, kMaxInvokeArguments> g{ };
    for (qsizetype a = 0; a < values.size(); ++a) {
        g.at(static_cast<std::size_t>(a)) =
                QGenericArgument(typeNames.at(a).constData(), values.at(a).constData());
    }

    QVariant ret;
    bool invoked = false;
    if (m.returnMetaType().isValid() && m.returnMetaType().id() != QMetaType::Void) {
        ret = QVariant(m.returnMetaType());
        invoked = m.invoke(o, Qt::DirectConnection,
                           QGenericReturnArgument(m.typeName(), ret.data()), g.at(0), g.at(1),
                           g.at(2), g.at(3), g.at(4), g.at(5), g.at(6), g.at(7), g.at(8), g.at(9));
    } else {
        invoked = m.invoke(o, Qt::DirectConnection, g.at(0), g.at(1), g.at(2), g.at(3), g.at(4),
                           g.at(5), g.at(6), g.at(7), g.at(8), g.at(9));
    }
    const QString signature = QString::fromLatin1(m.methodSignature());
    if (!invoked)
        return ToolResult::error(QStringLiteral("Invoking %1 failed").arg(signature));
    QString text = QStringLiteral("Invoked %1").arg(signature);
    if (ret.isValid())
        text += QStringLiteral(" -> ") + jsonText(variantToJson(ret));
    return ToolResult::text(text);
}

/// @brief The object_invoke tool: tries each overload with a matching argument count.
ToolResult objectInvoke(const QJsonObject &args)
{
    QString error;
    QObject *o = argumentObject(args, &error);
    if (!o)
        return ToolResult::error(error);
    const QByteArray name = args.value(QStringLiteral("method")).toString().toLatin1();
    const QJsonArray callArgs = args.value(QStringLiteral("args")).toArray();
    if (callArgs.size() > kMaxInvokeArguments) {
        return ToolResult::error(
                QStringLiteral("At most %1 arguments are supported").arg(kMaxInvokeArguments));
    }

    const QMetaObject *mo = o->metaObject();
    QStringList candidates;
    QString lastError;
    for (int i = 0; i < mo->methodCount(); ++i) {
        const QMetaMethod m = mo->method(i);
        if (m.name() != name || m.access() == QMetaMethod::Private)
            continue;
        candidates << QString::fromLatin1(m.methodSignature());
        if (m.parameterCount() != callArgs.size())
            continue;
        if (auto result = tryInvoke(o, m, callArgs, &lastError))
            return *result;
    }
    if (candidates.isEmpty()) {
        return ToolResult::error(QStringLiteral("%1 has no method named '%2'")
                                         .arg(describe(o), QString::fromLatin1(name)));
    }
    const QString reason =
            lastError.isEmpty() ? QString() : QStringLiteral(" (") + lastError + QLatin1Char(')');
    return ToolResult::error(
            QStringLiteral("No overload of '%1' accepts these arguments%2. Candidates: %3")
                    .arg(QString::fromLatin1(name), reason, candidates.join(QStringLiteral(", "))));
}

/// @brief Registers object_invoke.
void installObjectInvoke(Server &server)
{
    ToolDefinition def;
    def.name = QStringLiteral("object_invoke");
    def.title = QStringLiteral("Invoke method");
    def.description = QStringLiteral(
            "Call a slot, signal or Q_INVOKABLE method of an object, e.g. 'click', 'close' or "
            "'setCurrentIndex', with up to 10 arguments converted from JSON. For a QModelIndex, "
            "give a cell of the view's model: {row, column, parent}.");
    def.inputSchema = Schema::object(
            {
                    { QStringLiteral("object"),
                      Schema::property(JsonType::String, QStringLiteral("Object spec.")) },
                    { QStringLiteral("method"),
                      Schema::property(JsonType::String,
                                       QStringLiteral("Method name (without signature).")) },
                    { QStringLiteral("args"),
                      Schema::arrayProperty({ }, QStringLiteral("Arguments (default none).")) },
            },
            { QStringLiteral("object"), QStringLiteral("method") });
    server.addTool(def, objectInvoke);
}

} // namespace

void installIntrospectionTools(Server &server)
{
    server.appendInstructions(QStringLiteral(
            "Use object_tree to discover the application's objects (widgets, Qt Quick items, "
            "windows) and object_inspect, object_set and object_invoke to examine and change them. "
            "Tools that take an object accept an object spec: an id like '@0x7f..' from "
            "object_tree; an objectName or class name (a type written in QML matches by its QML "
            "name, e.g. 'ControlPanel'); 'Class#objectName'; 'Class[property=value]', e.g. "
            "'QPushButton[text=OK]', or [text*=part] for part of a value; or a '/'-separated "
            "path of those, each part searched below the previous one. Visible objects match "
            "first."));
    installObjectTree(server);
    installObjectInspect(server);
    installObjectSetProperty(server);
    installObjectInvoke(server);
    installSignalTools(server);
    installStateTools(server);
}

} // namespace Sonde
