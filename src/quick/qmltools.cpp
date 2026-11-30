/// @file qmltools.cpp
/// @brief The qml_eval tool.

#include <qtmcp/objecttree.h>
#include <qtmcp/qmltools.h>
#include <qtmcp/qmlwindowtools.h>
#include <qtmcp/schema.h>

#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtQml/QJSValue>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExpression>

#include <condition_variable>
#include <mutex>
#include <thread>

namespace QtMcp {

using namespace ObjectTree;

namespace {

/// @brief Default and longest time an expression may run.
constexpr int kDefaultTimeoutMs = 2000;
constexpr int kMaxTimeoutMs = 10000; ///< See kDefaultTimeoutMs.

/// @brief Interrupts @p engine's JavaScript if it is still running after @p ms milliseconds.
///
/// QJSEngine::setInterrupted() is meant to be called from another thread, which
/// is the only way to stop a loop that never returns to the event loop.
class Watchdog
{
public:
    /// @brief Starts watching.
    Watchdog(QJSEngine *engine, int ms) : m_engine(engine)
    {
        m_thread = std::thread([this, ms] {
            std::unique_lock lock(m_mutex);
            if (!m_done.wait_for(lock, std::chrono::milliseconds(ms),
                                 [this] { return m_finished; })) {
                m_fired = true;
                m_engine->setInterrupted(true);
            }
        });
    }
    /// @brief Stops watching, and clears the interruption so the engine works again.
    ~Watchdog()
    {
        {
            const std::scoped_lock lock(m_mutex);
            m_finished = true;
        }
        m_done.notify_one();
        m_thread.join();
        if (m_fired)
            m_engine->setInterrupted(false);
    }
    Q_DISABLE_COPY_MOVE(Watchdog)

    /// @brief Whether the time ran out (valid once the evaluation returned).
    bool fired()
    {
        const std::scoped_lock lock(m_mutex);
        return m_fired;
    }

private:
    QJSEngine *m_engine; ///< Engine to interrupt.
    std::mutex m_mutex; ///< Guards m_finished and m_fired.
    std::condition_variable m_done; ///< Signals that the evaluation returned.
    bool m_finished = false; ///< Set when the evaluation returned.
    bool m_fired = false; ///< Set when the engine was interrupted.
    std::thread m_thread; ///< The watching thread.
};

/// @brief @p v as JSON, unwrapping JavaScript values.
QJsonValue resultJson(const QVariant &v)
{
    if (v.metaType() == QMetaType::fromType<QJSValue>()) {
        const auto js = v.value<QJSValue>();
        if (js.isUndefined())
            return QStringLiteral("undefined");
        return variantToJson(js.toVariant());
    }
    return variantToJson(v);
}

/// @brief The qml_eval tool.
ToolResult qmlEval(const QJsonObject &args)
{
    QString error;
    QObject *o = find(args.value(QStringLiteral("object")).toString(), &error);
    if (!o)
        return ToolResult::error(error);
    QQmlContext *context = qmlContext(o);
    QQmlEngine *engine = qmlEngine(o);
    if (!context || !engine) {
        return ToolResult::error(
                QStringLiteral(
                        "%1 was not created by QML, so it has no QML context; give an object "
                        "declared in QML (object_inspect shows 'qml:' for those)")
                        .arg(describe(o)));
    }
    const QString source = args.value(QStringLiteral("expression")).toString();
    const int timeout = qBound(1, args.value(QStringLiteral("timeoutMs")).toInt(kDefaultTimeoutMs),
                               kMaxTimeoutMs);

    QQmlExpression expression(context, o, source);
    bool undefined = false;
    QElapsedTimer elapsed;
    elapsed.start();
    QVariant value;
    bool interrupted = false;
    {
        Watchdog watchdog(engine, timeout);
        value = expression.evaluate(&undefined);
        interrupted = watchdog.fired();
    }
    if (interrupted) {
        return ToolResult::error(
                QStringLiteral(
                        "Interrupted after %1 ms (the limit is timeoutMs=%2): the expression "
                        "didn't finish")
                        .arg(elapsed.elapsed())
                        .arg(timeout));
    }
    if (expression.hasError())
        return ToolResult::error(QStringLiteral("Error: ") + expression.error().toString());
    const QJsonValue json = undefined ? QJsonValue(QStringLiteral("undefined")) : resultJson(value);
    const QString text =
            QString::fromUtf8(QJsonDocument(QJsonArray{ json }).toJson(QJsonDocument::Compact))
                    .mid(1)
                    .chopped(1);
    return ToolResult::text(QStringLiteral("= %1").arg(text))
            .setStructuredContent({ { QStringLiteral("value"), json },
                                    { QStringLiteral("undefined"), undefined } });
}

} // namespace

void installQmlEvalTool(Server &server)
{
    ToolDefinition def;
    def.name = QStringLiteral("qml_eval");
    def.title = QStringLiteral("Evaluate QML");
    def.description =
            QStringLiteral("Evaluate a JavaScript expression in the QML context of an object "
                           "declared in QML, as a binding on that "
                           "object would: its properties, the ids of its file, context properties "
                           "and imports are in scope. E.g. "
                           "'listView.count', 'root.currentPage.objectName', 'model.get(0).name', "
                           "'Qt.platform.os'. Use it for state "
                           "that lives in QML rather than in properties object_inspect can see. "
                           "Assignments work too, and change the "
                           "application. Runs are interrupted after timeoutMs (default %1), so a "
                           "runaway loop can't freeze the "
                           "application. object_inspect shows the QML file and id of QML objects.")
                    .arg(kDefaultTimeoutMs);
    def.inputSchema = Schema::object(
            {
                    { QStringLiteral("object"),
                      Schema::property(
                              "string",
                              QStringLiteral("Object spec of an object declared in QML.")) },
                    { QStringLiteral("expression"),
                      Schema::property("string", QStringLiteral("JavaScript expression.")) },
                    { QStringLiteral("timeoutMs"),
                      Schema::property("integer",
                                       QStringLiteral("Longest run (default %1, at most %2).")
                                               .arg(kDefaultTimeoutMs)
                                               .arg(kMaxTimeoutMs)) },
            },
            { QStringLiteral("object"), QStringLiteral("expression") });
    server.addTool(def, qmlEval);
}

QmlTemplateTrust *installQmlTools(Server &server)
{
    if (!server.hasTool(QStringLiteral("qml_eval")))
        installQmlEvalTool(server);
    if (!server.hasTool(QStringLiteral("qml_binding")))
        installQmlBindingTool(server);
    return installQmlWindowTools(server);
}

} // namespace QtMcp
