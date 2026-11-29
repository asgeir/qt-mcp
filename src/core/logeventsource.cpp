/// @file logeventsource.cpp
/// @brief LogEventSource: Qt message handler that turns log output into events.

#include <qtmcp/logeventsource.h>

#include <QtCore/QMutex>
#include <QtCore/QPointer>
#include <QtCore/QThread>

#include <atomic>

namespace QtMcp {

namespace {

/// Process-wide state of the message handler. Qt allows exactly one handler,
/// so this is necessarily global; it is reached through a function to keep
/// initialization order well defined.
struct HandlerState
{
    QMutex mutex; ///< Guards instance.
    LogEventSource *instance = nullptr; ///< The active source, if any.
    std::atomic<QtMessageHandler> previous{nullptr}; ///< Handler to chain to.
};

/// @brief The process-wide handler state.
HandlerState &state()
{
    static HandlerState s;
    return s;
}

/// Set while this thread is inside messageHandler() (recursion guard).
bool &inHandler()
{
    thread_local bool flag = false;
    return flag;
}

/// @brief Maps a Qt message type to an MCP log level.
LogLevel levelFor(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg: return LogLevel::Debug;
    case QtInfoMsg: return LogLevel::Info;
    case QtWarningMsg: return LogLevel::Warning;
    case QtCriticalMsg: return LogLevel::Error;
    case QtFatalMsg: return LogLevel::Critical;
    }
    return LogLevel::Info;
}

/// @brief The installed Qt message handler: queues an event, then chains to the previous handler.
void messageHandler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    if (!inHandler()) {
        inHandler() = true; // anything logged while we capture goes straight through
        Event e;
        e.timestamp = QDateTime::currentDateTime();
        e.source = QStringLiteral("log");
        e.level = levelFor(type);
        e.message = message;
        if (context.category && qstrcmp(context.category, "default") != 0)
            e.category = QString::fromUtf8(context.category);
        if (context.file)
            e.data.insert(QStringLiteral("file"), QString::fromUtf8(context.file));
        if (context.line)
            e.data.insert(QStringLiteral("line"), context.line);
        if (context.function)
            e.data.insert(QStringLiteral("function"), QString::fromUtf8(context.function));

        const QMutexLocker lock(&state().mutex);
        if (state().instance) {
            if (QThread::currentThread() != state().instance->thread()) {
                const QString name = QThread::currentThread()->objectName();
                e.data.insert(QStringLiteral("thread"),
                              name.isEmpty() ? QStringLiteral("0x%1").arg(reinterpret_cast<quintptr>(QThread::currentThreadId()), 0, 16)
                                             : name);
            }
            // Always queue: the handler can run deep inside arbitrary code
            // (including our own transports), so never re-enter the server here.
            const QPointer<LogEventSource> target(state().instance);
            QMetaObject::invokeMethod(state().instance, [target, e] {
                if (target)
                    Q_EMIT target->eventOccurred(e);
            }, Qt::QueuedConnection);
        }
        inHandler() = false;
    }
    if (QtMessageHandler previous = state().previous.load())
        previous(type, context, message);
}

/// @brief Makes @p source the active instance unless one exists. @return Whether it did.
bool claimInstance(LogEventSource *source)
{
    const QMutexLocker lock(&state().mutex);
    if (state().instance)
        return false;
    state().instance = source;
    return true;
}

} // namespace

LogEventSource::LogEventSource(QObject *parent)
    : EventSource(QStringLiteral("log"), parent)
    , m_active(claimInstance(this))
{
    setDescription(QStringLiteral("Qt log output (qDebug/qInfo/qWarning/qCritical, including categorized logging)"));
    if (!m_active) {
        qWarning("QtMcp: only one LogEventSource can be active at a time");
        return;
    }
    // Returns the default handler if no custom one was installed.
    state().previous = qInstallMessageHandler(messageHandler);
}

LogEventSource::~LogEventSource()
{
    if (!m_active)
        return;
    {
        const QMutexLocker lock(&state().mutex);
        state().instance = nullptr;
    }
    qInstallMessageHandler(state().previous.exchange(nullptr));
}

} // namespace QtMcp
