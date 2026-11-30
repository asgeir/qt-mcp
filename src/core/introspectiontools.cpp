/// @file introspectiontools.cpp
/// @brief The object_tree / object_inspect / object_set_property / object_invoke tools.

#include "server_p.h"

#include <qtmcp/introspectiontools.h>
#include <qtmcp/objecttree.h>
#include <qtmcp/schema.h>

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QMetaMethod>
#include <QtCore/QMetaProperty>
#include <QtCore/QProperty>
#include <QtCore/QSet>

#include <algorithm>
#include <array>
#include <cstddef>

namespace QtMcp {

using namespace ObjectTree;

namespace {

/// @brief Object-spec syntax, appended to tool descriptions.
constexpr QLatin1StringView kObjectSpecHelp(
        "Object spec: an id like '@0x7f..' from object_tree, an objectName or class name (a "
        "type written in QML matches by its QML name, e.g. 'ControlPanel'), "
        "'Class#objectName', 'Class[property=value]' (e.g. 'QPushButton[text=OK]'), or a "
        "'/'-separated "
        "path of those where each part is searched below the previous one.");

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
    return find(args.value(QStringLiteral("object")).toString(), error);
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
        for (QObject *child : kids)
            visit(child, childDepth, print ? indent + 1 : indent);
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
    bool addLine(const QObject *o, int indent)
    {
        if (m_lines.size() >= m_maxNodes) {
            m_truncated = true;
            return false;
        }
        m_lines << QString(static_cast<qsizetype>(indent) * 2, QLatin1Char(' ')) + describe(o);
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
        QString error;
        QObject *root = find(args.value(QStringLiteral("root")).toString(), &error);
        if (!root)
            return ToolResult::error(error);
        start << root;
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
    def.description =
            QStringLiteral(
                    "Print the QObject tree as indented lines '@id Class#objectName text=\"...\"'. "
                    "Starts from the top-level windows and application object unless 'root' is "
                    "given. ")
            + kObjectSpecHelp;
    def.inputSchema = Schema::object({
            { QStringLiteral("root"),
              Schema::property("string",
                               QStringLiteral("Object spec of the subtree root (optional).")) },
            { QStringLiteral("depth"),
              Schema::property("integer",
                               QStringLiteral("Maximum depth (default 8). With className, only "
                                              "matching objects count.")) },
            { QStringLiteral("maxNodes"),
              Schema::property("integer",
                               QStringLiteral("Maximum number of lines (default 500).")) },
            { QStringLiteral("visibleOnly"),
              Schema::property(
                      "boolean",
                      QStringLiteral("Skip hidden objects and their children, such as closed menus "
                                     "and dialogs (default true, but false "
                                     "with className). Skipped subtrees are listed at the end.")) },
            { QStringLiteral("className"),
              Schema::property(
                      "string",
                      QStringLiteral("Only print objects of this class or inheriting it, e.g. "
                                     "'QAction', or a QML type written in QML, e.g. 'ControlPanel' "
                                     "(their ancestors are still traversed, "
                                     "including hidden ones unless visibleOnly is true).")) },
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

/// @brief "  name: Type = value" lines for the static and dynamic properties of @p o.
///
/// A BINDABLE property with a binding is marked "(bound)". Properties declared
/// in QML aren't BINDABLE (the QML engine keeps their bindings itself); the
/// qml_binding tool covers those.
QStringList propertyLines(QObject *o)
{
    QStringList out;
    const QMetaObject *mo = o->metaObject();
    for (int i = 0; i < mo->propertyCount(); ++i) {
        const QMetaProperty p = mo->property(i);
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
        if (name.startsWith("_q_"))
            continue;
        out << QStringLiteral("  %1 (dynamic) = %2")
                        .arg(QString::fromLatin1(name),
                             jsonText(variantToJson(o->property(name.constData()))));
    }
    return out;
}

/// @brief The "signals:", "slots:" and "invokables:" sections for @p mo (QObject's own methods omitted).
QStringList methodLines(const QMetaObject *mo)
{
    QStringList sigList;
    QStringList slotList;
    QStringList invokables;
    for (int i = QObject::staticMetaObject.methodCount(); i < mo->methodCount(); ++i) {
        const QMetaMethod m = mo->method(i);
        if (m.access() == QMetaMethod::Private || m.name().startsWith("_q_"))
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
    out << QString() << QStringLiteral("properties:") << propertyLines(o);
    if (args.value(QStringLiteral("methods")).toBool(true))
        out << methodLines(o->metaObject());
    return ToolResult::text(out.join(QLatin1Char('\n')));
}

/// @brief Registers object_inspect.
void installObjectInspect(Server &server)
{
    ToolDefinition def;
    def.name = QStringLiteral("object_inspect");
    def.title = QStringLiteral("Inspect object");
    def.description = QStringLiteral("Show an object's class hierarchy, properties with current "
                                     "values, signals, slots and "
                                     "invokable methods. A C++ property declared BINDABLE "
                                     "whose value comes from a binding is marked (bound); for "
                                     "properties declared in QML, use qml_binding. ")
            + kObjectSpecHelp;
    def.inputSchema = Schema::object(
            {
                    { QStringLiteral("object"),
                      Schema::property("string", QStringLiteral("Object spec.")) },
                    { QStringLiteral("methods"),
                      Schema::property(
                              "boolean",
                              QStringLiteral("Include signals/slots/invokables (default true).")) },
            },
            { QStringLiteral("object") });
    def.annotations = QJsonObject{ { QStringLiteral("readOnlyHint"), true } };
    server.addTool(def, objectInspect);
}

// --- object_set_property -------------------------------------------------

/// @brief The object_set_property tool.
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
        QVariant v;
        if (!jsonToVariant(value, p.metaType(), &v, &error))
            return ToolResult::error(error);
        if (!p.write(o, v)) {
            return ToolResult::error(
                    QStringLiteral("Writing property '%1' failed").arg(QString::fromLatin1(name)));
        }
    }
    return ToolResult::text(QStringLiteral("%1.%2 = %3")
                                    .arg(describe(o), QString::fromLatin1(name),
                                         jsonText(variantToJson(o->property(name.constData())))));
}

/// @brief Registers object_set_property.
void installObjectSetProperty(Server &server)
{
    ToolDefinition def;
    def.name = QStringLiteral("object_set_property");
    def.title = QStringLiteral("Set property");
    def.description =
            QStringLiteral(
                    "Set a property on an object. Values are JSON: numbers, strings, booleans, "
                    "enum key names, "
                    "{x,y,width,height} for geometry types, object specs for QObject* properties. "
                    "Unknown property names create dynamic properties. ")
            + kObjectSpecHelp;
    def.inputSchema = Schema::object(
            {
                    { QStringLiteral("object"),
                      Schema::property("string", QStringLiteral("Object spec.")) },
                    { QStringLiteral("property"),
                      Schema::property("string", QStringLiteral("Property name.")) },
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
        QVariant v;
        if (!jsonToVariant(callArgs.at(a), m.parameterMetaType(a), &v, conversionError))
            return std::nullopt;
        values << v;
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
    def.description = QStringLiteral("Invoke a slot, signal or Q_INVOKABLE method on an object "
                                     "(e.g. 'click', 'close', "
                                     "'setCurrentIndex'). Arguments are converted from JSON to the "
                                     "parameter types; up to 10. ")
            + kObjectSpecHelp;
    def.inputSchema = Schema::object(
            {
                    { QStringLiteral("object"),
                      Schema::property("string", QStringLiteral("Object spec.")) },
                    { QStringLiteral("method"),
                      Schema::property("string",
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
    server.appendInstructions(QStringLiteral("Use object_tree to discover the application's "
                                             "objects (widgets, Qt Quick items, windows) "
                                             "and object_inspect / object_set_property / "
                                             "object_invoke to examine and manipulate them. "
                                             "Objects are addressed by specs such as '@0x..' ids, "
                                             "objectNames or 'Class[text=Label]'."));
    installObjectTree(server);
    installObjectInspect(server);
    installObjectSetProperty(server);
    installObjectInvoke(server);
    installSignalTools(server);
    installStateTools(server);
}

} // namespace QtMcp
