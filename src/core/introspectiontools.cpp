/// @file introspectiontools.cpp
/// @brief The object_tree / object_inspect / object_set_property / object_invoke tools.

#include <qtmcp/introspectiontools.h>
#include <qtmcp/objecttree.h>

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QMetaMethod>
#include <QtCore/QMetaProperty>
#include <cstddef>

namespace QtMcp {

using namespace ObjectTree;

/// @brief A JSON Schema property of @p type.
static QJsonObject prop(const char *type, const QString &description)
{
    return QJsonObject{{QStringLiteral("type"), QString::fromLatin1(type)},
                       {QStringLiteral("description"), description}};
}

/// @brief An object JSON Schema with the given properties.
static QJsonObject schema(const QJsonObject &properties, const QStringList &required = {})
{
    QJsonObject s{{QStringLiteral("type"), QStringLiteral("object")},
                  {QStringLiteral("properties"), properties}};
    if (!required.isEmpty())
        s.insert(QStringLiteral("required"), QJsonArray::fromStringList(required));
    return s;
}

/// @brief Object-spec syntax, appended to tool descriptions.
constexpr QLatin1StringView kObjectSpecHelp(
    "Object spec: an id like '@0x7f..' from object_tree, an objectName or class name, "
    "'Class#objectName', 'Class[property=value]' (e.g. 'QPushButton[text=OK]'), or a '/'-separated "
    "path of those where each part is searched below the previous one.");

/// @brief Whether @p o has a false "visible" property.
static bool isHidden(const QObject *o)
{
    const int vis = o->metaObject()->indexOfProperty("visible");
    return vis >= 0 && !o->metaObject()->property(vis).read(o).toBool();
}

void installIntrospectionTools(Server &server)
{
    server.appendInstructions(QStringLiteral(
        "Use object_tree to discover the application's objects (widgets, Qt Quick items, windows) "
        "and object_inspect / object_set_property / object_invoke to examine and manipulate them. "
        "Objects are addressed by specs such as '@0x..' ids, objectNames or 'Class[text=Label]'."));

    // --- object_tree ------------------------------------------------------
    {
        ToolDefinition def;
        def.name = QStringLiteral("object_tree");
        def.title = QStringLiteral("Object tree");
        def.description = QStringLiteral(
            "Print the QObject tree as indented lines '@id Class#objectName text=\"...\"'. "
            "Starts from the top-level windows and application object unless 'root' is given. ")
            + kObjectSpecHelp;
        def.inputSchema = schema({
            {QStringLiteral("root"), prop("string", QStringLiteral("Object spec of the subtree root (optional)."))},
            {QStringLiteral("depth"), prop("integer", QStringLiteral("Maximum depth (default 8)."))},
            {QStringLiteral("maxNodes"), prop("integer", QStringLiteral("Maximum number of lines (default 500)."))},
            {QStringLiteral("visibleOnly"), prop("boolean", QStringLiteral("Skip hidden objects and their children (default true)."))},
            {QStringLiteral("className"), prop("string", QStringLiteral("Only print objects inheriting this class (their ancestors are still traversed)."))},
        });
        def.annotations = QJsonObject{{QStringLiteral("readOnlyHint"), true}};

        server.addTool(def, [](const QJsonObject &args) {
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
            const int maxDepth = qBound(0, args.value(QStringLiteral("depth")).toInt(8), 64);
            const int maxNodes = qBound(1, args.value(QStringLiteral("maxNodes")).toInt(500), 20000);
            const bool visibleOnly = args.value(QStringLiteral("visibleOnly")).toBool(true);
            const QByteArray cls = args.value(QStringLiteral("className")).toString().toLatin1();

            QStringList lines;
            int skippedHidden = 0;
            bool truncated = false;
            QSet<QObject *> seen;
            std::function<void(QObject *, int, int)> visit = [&](QObject *o, int depth, int indent) {
                if (truncated || seen.contains(o))
                    return;
                seen.insert(o);
                if (visibleOnly && isHidden(o)) {
                    ++skippedHidden;
                    return;
                }
                const bool print = cls.isEmpty() || o->inherits(cls.constData());
                if (print) {
                    if (lines.size() >= maxNodes) {
                        truncated = true;
                        return;
                    }
                    lines << QString(static_cast<qsizetype>(indent * 2), QLatin1Char(' ')) + describe(o);
                }
                const QObjectList kids = children(o);
                if (depth >= maxDepth) {
                    if (!kids.isEmpty() && print)
                        lines.last() += QStringLiteral(" [+%1 children]").arg(kids.size());
                    return;
                }
                for (QObject *child : kids)
                    visit(child, depth + 1, print ? indent + 1 : indent);
            };
            for (QObject *r : std::as_const(start))
                visit(r, 0, 0);

            QString text = lines.join(QLatin1Char('\n'));
            if (truncated)
                text += QStringLiteral("\n... truncated at %1 lines (use root/depth/maxNodes)").arg(maxNodes);
            if (skippedHidden)
                text += QStringLiteral("\n(%1 hidden subtree(s) omitted; pass visibleOnly=false to include)").arg(skippedHidden);
            return ToolResult::text(text);
        });
    }

    // --- object_inspect -----------------------------------------------------
    {
        ToolDefinition def;
        def.name = QStringLiteral("object_inspect");
        def.title = QStringLiteral("Inspect object");
        def.description = QStringLiteral(
            "Show an object's class hierarchy, properties with current values, signals, slots and "
            "invokable methods. ") + kObjectSpecHelp;
        def.inputSchema = schema({
            {QStringLiteral("object"), prop("string", QStringLiteral("Object spec."))},
            {QStringLiteral("methods"), prop("boolean", QStringLiteral("Include signals/slots/invokables (default true)."))},
        }, {QStringLiteral("object")});
        def.annotations = QJsonObject{{QStringLiteral("readOnlyHint"), true}};

        server.addTool(def, [](const QJsonObject &args) {
            QString error;
            QObject *o = find(args.value(QStringLiteral("object")).toString(), &error);
            if (!o)
                return ToolResult::error(error);

            QStringList out;
            out << describe(o);
            QStringList chain;
            for (const QMetaObject *mo = o->metaObject(); mo; mo = mo->superClass())
                chain << QString::fromLatin1(mo->className());
            out << QStringLiteral("inherits: ") + chain.join(QStringLiteral(" > "));
            if (const QObject *p = o->parent())
                out << QStringLiteral("parent: ") + describe(p);
            out << QStringLiteral("children: %1").arg(children(o).size());

            out << QString() << QStringLiteral("properties:");
            const QMetaObject *mo = o->metaObject();
            for (int i = 0; i < mo->propertyCount(); ++i) {
                const QMetaProperty p = mo->property(i);
                const QJsonValue v = variantToJson(p.read(o));
                QString value = QString::fromUtf8(QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact));
                value = value.mid(1, value.size() - 2);
                if (value.size() > 200)
                    value = value.left(197) + QStringLiteral("...");
                out << QStringLiteral("  %1: %2 = %3%4")
                           .arg(QString::fromLatin1(p.name()), QString::fromLatin1(p.typeName()), value,
                                p.isWritable() ? QString() : QStringLiteral(" (read-only)"));
            }
            const auto dynamicNames = o->dynamicPropertyNames();
            for (const QByteArray &name : dynamicNames) {
                if (name.startsWith("_q_"))
                    continue;
                const QJsonValue v = variantToJson(o->property(name.constData()));
                const QString value = QString::fromUtf8(QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact));
                out << QStringLiteral("  %1 (dynamic) = %2").arg(QString::fromLatin1(name), value.mid(1, value.size() - 2));
            }

            if (args.value(QStringLiteral("methods")).toBool(true)) {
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
                    case QMetaMethod::Signal: sigList << sig; break;
                    case QMetaMethod::Slot: slotList << sig; break;
                    case QMetaMethod::Method: invokables << sig; break;
                    default: break;
                    }
                }
                if (!sigList.isEmpty())
                    out << QString() << QStringLiteral("signals:") << QStringLiteral("  ") + sigList.join(QStringLiteral("\n  "));
                if (!slotList.isEmpty())
                    out << QString() << QStringLiteral("slots:") << QStringLiteral("  ") + slotList.join(QStringLiteral("\n  "));
                if (!invokables.isEmpty())
                    out << QString() << QStringLiteral("invokables:") << QStringLiteral("  ") + invokables.join(QStringLiteral("\n  "));
            }
            return ToolResult::text(out.join(QLatin1Char('\n')));
        });
    }

    // --- object_set_property ----------------------------------------------
    {
        ToolDefinition def;
        def.name = QStringLiteral("object_set_property");
        def.title = QStringLiteral("Set property");
        def.description = QStringLiteral(
            "Set a property on an object. Values are JSON: numbers, strings, booleans, enum key names, "
            "{x,y,width,height} for geometry types, object specs for QObject* properties. "
            "Unknown property names create dynamic properties. ") + kObjectSpecHelp;
        def.inputSchema = schema({
            {QStringLiteral("object"), prop("string", QStringLiteral("Object spec."))},
            {QStringLiteral("property"), prop("string", QStringLiteral("Property name."))},
            {QStringLiteral("value"), QJsonObject{{QStringLiteral("description"), QStringLiteral("New value (any JSON type).")}}},
        }, {QStringLiteral("object"), QStringLiteral("property"), QStringLiteral("value")});
        def.annotations = QJsonObject{{QStringLiteral("destructiveHint"), false}};

        server.addTool(def, [](const QJsonObject &args) {
            QString error;
            QObject *o = find(args.value(QStringLiteral("object")).toString(), &error);
            if (!o)
                return ToolResult::error(error);
            const QByteArray name = args.value(QStringLiteral("property")).toString().toLatin1();
            const QJsonValue value = args.value(QStringLiteral("value"));
            const int idx = o->metaObject()->indexOfProperty(name.constData());
            if (idx >= 0) {
                const QMetaProperty p = o->metaObject()->property(idx);
                if (!p.isWritable())
                    return ToolResult::error(QStringLiteral("Property '%1' is read-only").arg(QString::fromLatin1(name)));
                QVariant v;
                if (!jsonToVariant(value, p.metaType(), &v, &error))
                    return ToolResult::error(error);
                if (!p.write(o, v))
                    return ToolResult::error(QStringLiteral("Writing property '%1' failed").arg(QString::fromLatin1(name)));
            } else {
                o->setProperty(name.constData(), value.toVariant());
            }
            const QJsonValue now = variantToJson(o->property(name.constData()));
            const QString nowText = QString::fromUtf8(QJsonDocument(QJsonArray{now}).toJson(QJsonDocument::Compact));
            return ToolResult::text(QStringLiteral("%1.%2 = %3")
                                        .arg(describe(o), QString::fromLatin1(name), nowText.mid(1, nowText.size() - 2)));
        });
    }

    // --- object_invoke -----------------------------------------------------
    {
        ToolDefinition def;
        def.name = QStringLiteral("object_invoke");
        def.title = QStringLiteral("Invoke method");
        def.description = QStringLiteral(
            "Invoke a slot, signal or Q_INVOKABLE method on an object (e.g. 'click', 'close', "
            "'setCurrentIndex'). Arguments are converted from JSON to the parameter types; up to 10. ")
            + kObjectSpecHelp;
        def.inputSchema = schema({
            {QStringLiteral("object"), prop("string", QStringLiteral("Object spec."))},
            {QStringLiteral("method"), prop("string", QStringLiteral("Method name (without signature)."))},
            {QStringLiteral("args"), QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                                 {QStringLiteral("description"), QStringLiteral("Arguments (default none).")}}},
        }, {QStringLiteral("object"), QStringLiteral("method")});

        server.addTool(def, [](const QJsonObject &args) {
            QString error;
            QObject *o = find(args.value(QStringLiteral("object")).toString(), &error);
            if (!o)
                return ToolResult::error(error);
            const QByteArray name = args.value(QStringLiteral("method")).toString().toLatin1();
            const QJsonArray callArgs = args.value(QStringLiteral("args")).toArray();
            if (callArgs.size() > 10)
                return ToolResult::error(QStringLiteral("At most 10 arguments are supported"));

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

                QList<QVariant> values;
                QList<QByteArray> typeNames;
                bool ok = true;
                for (int a = 0; a < m.parameterCount(); ++a) {
                    QVariant v;
                    if (!jsonToVariant(callArgs.at(a), m.parameterMetaType(a), &v, &lastError)) {
                        ok = false;
                        break;
                    }
                    values << v;
                    typeNames << m.parameterTypeName(a);
                }
                if (!ok)
                    continue;

                std::array<QGenericArgument, 10> g{};
                for (qsizetype a = 0; a < values.size(); ++a)
                    g.at(static_cast<std::size_t>(a)) = QGenericArgument(typeNames.at(a).constData(), values.at(a).constData());

                QVariant ret;
                bool invoked = false;
                if (m.returnMetaType().isValid() && m.returnMetaType().id() != QMetaType::Void) {
                    ret = QVariant(m.returnMetaType());
                    invoked = m.invoke(o, Qt::DirectConnection, QGenericReturnArgument(m.typeName(), ret.data()),
                                       g.at(0), g.at(1), g.at(2), g.at(3), g.at(4), g.at(5), g.at(6), g.at(7), g.at(8), g.at(9));
                } else {
                    invoked = m.invoke(o, Qt::DirectConnection,
                                       g.at(0), g.at(1), g.at(2), g.at(3), g.at(4), g.at(5), g.at(6), g.at(7), g.at(8), g.at(9));
                }
                if (!invoked)
                    return ToolResult::error(QStringLiteral("Invoking %1 failed").arg(QString::fromLatin1(m.methodSignature())));
                QString text = QStringLiteral("Invoked %1").arg(QString::fromLatin1(m.methodSignature()));
                if (ret.isValid()) {
                    const QString r = QString::fromUtf8(QJsonDocument(QJsonArray{variantToJson(ret)}).toJson(QJsonDocument::Compact));
                    text += QStringLiteral(" -> ") + r.mid(1, r.size() - 2);
                }
                return ToolResult::text(text);
            }
            if (candidates.isEmpty())
                return ToolResult::error(QStringLiteral("%1 has no method named '%2'").arg(describe(o), QString::fromLatin1(name)));
            return ToolResult::error(QStringLiteral("No overload of '%1' accepts these arguments%2. Candidates: %3")
                                         .arg(QString::fromLatin1(name),
                                              lastError.isEmpty() ? QString() : QStringLiteral(" (") + lastError + QLatin1Char(')'),
                                              candidates.join(QStringLiteral(", "))));
        });
    }
}

} // namespace QtMcp
