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
    QMutex mutex; ///< Guards instance and installed.
    LogEventSource *instance = nullptr; ///< The active source, if any.
    std::atomic<QtMessageHandler> previous{ nullptr }; ///< Handler to chain to.
    /// @brief Whether messageHandler() is part of Qt's handler chain. It can stay
    ///        there, passing messages through, after its source is gone (see ~LogEventSource).
    bool installed = false;
};

/// @brief The process-wide handler state.
HandlerState &state()
{
    static HandlerState s;
    return s;
}

/// @brief Set while this thread is inside messageHandler() (recursion guard).
bool &inHandler()
{
    thread_local bool flag = false;
    return flag;
}

/// @brief Maps a Qt message type to an MCP log level.
LogLevel levelFor(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg:
        return LogLevel::Debug;
    case QtInfoMsg:
        return LogLevel::Info;
    case QtWarningMsg:
        return LogLevel::Warning;
    case QtCriticalMsg:
        return LogLevel::Error;
    case QtFatalMsg:
        return LogLevel::Critical;
    }
    return LogLevel::Info;
}

/// @brief The event for one log message (without the "thread" field).
Event eventFor(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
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
    return e;
}

/// @brief The calling thread's objectName, or its id if it has none.
QString currentThreadName()
{
    const QString name = QThread::currentThread()->objectName();
    return name.isEmpty() ? QStringLiteral("0x%1").arg(
                                    reinterpret_cast<quintptr>(QThread::currentThreadId()), 0, 16)
                          : name;
}

/// @brief Hands @p e to the active source, if there is one.
///
/// The handler can run deep inside arbitrary code (including our own
/// transports), so it never re-enters the server: on the source's thread the
/// event is queued; from other threads it is emitted, and the server's
/// receiver only records it and queues the rest (see EventBuffer).
void post(Event e)
{
    const QMutexLocker lock(&state().mutex);
    LogEventSource *source = state().instance;
    if (!source)
        return;
    if (QThread::currentThread() != source->thread()) {
        // Another thread: emitted here (under the lock, which keeps the source
        // alive), so the server buffers it even while the source's thread is
        // blocked. The server's receiver only does bookkeeping and queues the rest.
        e.data.insert(QStringLiteral("thread"), currentThreadName());
        Q_EMIT source->eventOccurred(e);
        return;
    }
    const QPointer<LogEventSource> target(source);
    QMetaObject::invokeMethod(
            source,
            [target, e] {
                if (target)
                    Q_EMIT target->eventOccurred(e);
            },
            Qt::QueuedConnection);
}

/// @brief The installed Qt message handler: queues an event, then chains to the previous handler.
void messageHandler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    if (!inHandler()) {
        inHandler() = true; // anything logged while we capture goes straight through
        post(eventFor(type, context, message));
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
    : EventSource(QStringLiteral("log"), parent), m_active(claimInstance(this))
{
    setDescription(QStringLiteral(
            "Qt log output (qDebug/qInfo/qWarning/qCritical, including categorized logging)"));
    if (!m_active) {
        qWarning("QtMcp: only one LogEventSource can be active at a time");
        return;
    }
    const QMutexLocker lock(&state().mutex);
    if (!state().installed) {
        // Returns the default handler if no custom one was installed.
        state().previous = qInstallMessageHandler(messageHandler);
        state().installed = true;
    }
    // Otherwise our handler is still in the chain from an earlier source (see
    // the destructor); installing it again would make the chain loop.
}

LogEventSource::~LogEventSource()
{
    if (!m_active)
        return;
    const QMutexLocker lock(&state().mutex);
    state().instance = nullptr;
    // Put the previous handler back, but only if ours is still the current one.
    // If something installed its own handler after us, that handler chains to
    // ours: keep both, with ours passing messages through to the previous one.
    const QtMessageHandler current = qInstallMessageHandler(state().previous.load());
    if (current == messageHandler) {
        state().installed = false;
    } else {
        qInstallMessageHandler(current);
    }
}

} // namespace QtMcp
