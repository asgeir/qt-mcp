/// @file main.cpp
/// @brief qtmcp-bridge: exposes a QtMcp local-socket server as a stdio MCP server.

// qtmcp-bridge: exposes a QtMcp local-socket server as a stdio MCP server.
//
//   qtmcp-bridge [--wait | --wait-timeout SECONDS] [--reconnect [--hold SECONDS]] <local server name or path>
//
// Lines read from stdin are forwarded to the socket and lines from the socket
// are written to stdout, so any stdio-only MCP client can talk to an
// application that called Server::listenLocal(). Diagnostics go to stderr.
//
// When stdin closes, the bridge still delivers everything it has read and
// waits (up to kDrainTimeoutMs) for the responses to the requests it passed
// on, so piping a fixed list of requests through it works.
//
// With --reconnect, the bridge outlives the application: when the connection
// closes (the application exited or is restarting), it answers the requests
// left unanswered with an error, holds new ones (for 15 s, or --hold), and
// reconnects when the application is back. It then replays the client's
// handshake (initialize, notifications/initialized, logging/setLevel and
// resource subscriptions) with ids of its own, swallows the answers, and tells
// the client the tool and resource lists may have changed. So the MCP client
// keeps one working connection across any number of restarts.

#include <QtCore/QCommandLineParser>
#include <QtCore/QCoreApplication>
#include <QtCore/QDeadlineTimer>
#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QHash>
#include <QtCore/QSet>
#include <QtCore/QTimer>
#include <QtNetwork/QLocalSocket>

#include <cstdio>
#include <iostream>
#include <string>
#include <thread>
#include <utility>

namespace {

/// @brief How often a waiting bridge retries the connection.
constexpr int kRetryIntervalMs = 500;
/// @brief After stdin closes, the longest the bridge waits for outstanding responses.
constexpr int kDrainTimeoutMs = 30000;
/// @brief With --reconnect, how long a request sent while the application is away is held by default.
constexpr int kDefaultHoldSeconds = 15;
/// @brief JSON-RPC error code for "the application is not connected" (server-defined range).
constexpr int kNotConnectedCode = -32000;
/// @brief Prefix of the ids the bridge uses for its own (replayed) requests.
constexpr QLatin1StringView kOwnIdPrefix("qtmcp-bridge:");

/// @brief The messages in a JSON-RPC line: one object, or the elements of a batch.
QList<QJsonObject> messagesIn(const QByteArray &line)
{
    const QJsonDocument doc = QJsonDocument::fromJson(line);
    QList<QJsonObject> out;
    if (doc.isObject()) {
        out << doc.object();
    } else {
        for (const auto &m : doc.array())
            out << m.toObject();
    }
    return out;
}

/// @brief An id as a hash key (its compact JSON text, so 1 and "1" differ).
QString idKey(const QJsonValue &id)
{
    return QString::fromUtf8(QJsonDocument(QJsonArray{ id }).toJson(QJsonDocument::Compact));
}

/// @brief The ids of the requests (@p requests true: have a method) or responses
///        (false: no method) in @p line, by idKey().
QHash<QString, QJsonValue> messageIds(const QByteArray &line, bool requests)
{
    QHash<QString, QJsonValue> ids;
    for (const QJsonObject &o : messagesIn(line)) {
        if (o.contains(QStringLiteral("id")) && o.contains(QStringLiteral("method")) == requests)
            ids.insert(idKey(o.value(QStringLiteral("id"))), o.value(QStringLiteral("id")));
    }
    return ids;
}

/// @brief One line of JSON-RPC: @p message, compact, with a newline.
QByteArray jsonLine(const QJsonObject &message)
{
    return QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';
}

/// @brief A JSON-RPC error response to @p id saying the application is not connected.
QByteArray notConnectedError(const QJsonValue &id, const QString &message)
{
    return jsonLine({ { QStringLiteral("jsonrpc"), QStringLiteral("2.0") },
                      { QStringLiteral("id"), id },
                      { QStringLiteral("error"),
                        QJsonObject{ { QStringLiteral("code"), kNotConnectedCode },
                                     { QStringLiteral("message"), message } } } });
}

/// @brief What the client set up on its connection, so it can be replayed to a restarted application.
class Handshake
{
public:
    /// @brief Notes the parts of a client message that set up the session.
    void observe(const QJsonObject &message)
    {
        const QString method = message.value(QStringLiteral("method")).toString();
        const QJsonObject params = message.value(QStringLiteral("params")).toObject();
        if (method == QLatin1StringView("initialize")) {
            m_initialize = params;
            m_initialized = false;
            m_logLevel = { };
            m_subscriptions.clear();
        } else if (method == QLatin1StringView("notifications/initialized")) {
            m_initialized = true;
        } else if (method == QLatin1StringView("logging/setLevel")) {
            m_logLevel = params;
        } else if (method == QLatin1StringView("resources/subscribe")) {
            m_subscriptions.insert(params.value(QStringLiteral("uri")).toString());
        } else if (method == QLatin1StringView("resources/unsubscribe")) {
            m_subscriptions.remove(params.value(QStringLiteral("uri")).toString());
        }
    }

    /// @brief Whether the client has sent initialize (so there is something to replay).
    bool isEmpty() const { return m_initialize.isEmpty(); }

    /// @brief The lines that set the session up again; @p ids receives the keys of the requests among them.
    QByteArray replay(QSet<QString> *ids)
    {
        QByteArray out;
        const auto request = [&](const QString &method, const QJsonObject &params) {
            const QString id = kOwnIdPrefix + QString::number(++m_nextId);
            ids->insert(idKey(id));
            out += jsonLine({ { QStringLiteral("jsonrpc"), QStringLiteral("2.0") },
                              { QStringLiteral("id"), id },
                              { QStringLiteral("method"), method },
                              { QStringLiteral("params"), params } });
        };
        request(QStringLiteral("initialize"), m_initialize);
        if (m_initialized) {
            out += jsonLine(
                    { { QStringLiteral("jsonrpc"), QStringLiteral("2.0") },
                      { QStringLiteral("method"), QStringLiteral("notifications/initialized") } });
        }
        if (!m_logLevel.isEmpty())
            request(QStringLiteral("logging/setLevel"), m_logLevel);
        for (const QString &uri : m_subscriptions)
            request(QStringLiteral("resources/subscribe"), { { QStringLiteral("uri"), uri } });
        return out;
    }

private:
    QJsonObject m_initialize; ///< Params of the client's initialize.
    bool m_initialized = false; ///< Whether it sent notifications/initialized.
    QJsonObject m_logLevel; ///< Params of its last logging/setLevel.
    QSet<QString> m_subscriptions; ///< Resources it subscribed to.
    int m_nextId = 0; ///< Counter for the bridge's own request ids.
};

/// @brief How long to keep retrying a failed connection, and whether to survive a disconnection.
struct RetryPolicy
{
    bool retry = false; ///< Whether to retry at all.
    int seconds = 0; ///< Give up after this long; 0 means never.
    bool reconnect = false; ///< Whether to reconnect after the server closes the connection.
    int holdSeconds =
            kDefaultHoldSeconds; ///< With reconnect: how long to hold requests while the server is away.
};

/// @brief Copies lines between stdin/stdout and a QLocalSocket.
class Bridge : public QObject
{
public:
    /// @brief A bridge to the local server @p name.
    Bridge(QString name, RetryPolicy policy) : m_name(std::move(name)), m_policy(policy)
    {
        m_retry.setSingleShot(true);
        m_retry.setInterval(kRetryIntervalMs);
        connect(&m_retry, &QTimer::timeout, this, &Bridge::connectNow);
        connect(&m_socket, &QLocalSocket::connected, this, &Bridge::onConnected);
        connect(&m_socket, &QLocalSocket::errorOccurred, this, &Bridge::onError);
        connect(&m_socket, &QLocalSocket::disconnected, this, &Bridge::onDisconnected);
        m_holdCheck.setInterval(250);
        connect(&m_holdCheck, &QTimer::timeout, this, &Bridge::expireHeld);
        connect(&m_socket, &QLocalSocket::readyRead, this, &Bridge::onReadyRead);
        connect(&m_socket, &QLocalSocket::bytesWritten, this, &Bridge::finishIfDone);
    }

    /// @brief Starts connecting once the event loop runs (so an immediate failure can exit() it).
    void start()
    {
        m_waited.start();
        QTimer::singleShot(0, this, &Bridge::connectNow);
    }

    /// @brief Forwards one line read from stdin (newline included).
    void onStdinLine(const QByteArray &line)
    {
        const QHash<QString, QJsonValue> ids = messageIds(line, true);
        for (auto it = ids.begin(); it != ids.end(); ++it)
            m_outstanding.insert(it.key(), it.value());
        for (const QJsonObject &m : messagesIn(line))
            m_handshake.observe(m);
        if (m_socket.state() == QLocalSocket::ConnectedState) {
            m_socket.write(line);
        } else if (m_everConnected) {
            m_held.append({ line, ids,
                            QDeadlineTimer(qint64{ m_policy.holdSeconds } * 1000) }); // restarting
        } else {
            m_pending += line;
        }
    }

    /// @brief Stdin reached end of file: finish once everything has been delivered and answered.
    void onStdinClosed()
    {
        m_stdinClosed = true;
        if (m_everConnected && m_socket.state() != QLocalSocket::ConnectedState) {
            // Reconnecting, and the client has gone: answer what is held, then stop.
            for (Held &h : m_held)
                h.deadline = QDeadlineTimer(0);
            expireHeld();
            QCoreApplication::exit(0);
            return;
        }
        QTimer::singleShot(kDrainTimeoutMs, this, [this] {
            (void)std::fprintf(stderr, "qtmcp-bridge: gave up waiting for %lld response(s)\n",
                               static_cast<long long>(m_outstanding.size()));
            QCoreApplication::exit(1);
        });
        finishIfDone();
    }

private:
    /// @brief Starts a connection attempt.
    void connectNow() { m_socket.connectToServer(m_name); }

    /// @brief Sends what arrived on stdin before the connection; after a reconnection,
    ///        replays the handshake first and tells the client its lists may have changed.
    void onConnected()
    {
        (void)std::fprintf(stderr, "qtmcp-bridge: %s %s\n",
                           m_everConnected ? "reconnected to" : "connected to",
                           qPrintable(m_socket.fullServerName()));
        const bool reconnected = m_everConnected;
        m_everConnected = true;
        m_waited.invalidate();
        if (reconnected) {
            m_holdCheck.stop();
            if (!m_handshake.isEmpty())
                m_socket.write(m_handshake.replay(&m_ownIds));
            for (const Held &h : std::exchange(m_held, { }))
                m_socket.write(h.line);
            if (!m_handshake.isEmpty()) {
                for (const char *list : { "notifications/tools/list_changed",
                                          "notifications/resources/list_changed" }) {
                    writeStdout(
                            jsonLine({ { QStringLiteral("jsonrpc"), QStringLiteral("2.0") },
                                       { QStringLiteral("method"), QString::fromLatin1(list) } }));
                }
            }
        }
        if (!m_pending.isEmpty())
            m_socket.write(std::exchange(m_pending, { }));
        finishIfDone();
    }

    /// @brief The server closed the connection: exit, or (with --reconnect) answer what was
    ///        left unanswered and start waiting for the application to come back.
    void onDisconnected()
    {
        if (!m_policy.reconnect || m_stdinClosed) {
            (void)std::fprintf(stderr, "qtmcp-bridge: server closed the connection\n");
            QCoreApplication::exit(0);
            return;
        }
        (void)std::fprintf(
                stderr,
                "qtmcp-bridge: server closed the connection; waiting for it to come back\n");
        m_buffer.clear();
        m_ownIds.clear();
        for (auto it = m_outstanding.cbegin(); it != m_outstanding.cend(); ++it) {
            writeStdout(notConnectedError(
                    it.value(),
                    QStringLiteral("The application closed the connection before answering (it "
                                   "exited, crashed or is restarting). "
                                   "qtmcp-bridge reconnects when it is back; send the request "
                                   "again then.")));
        }
        m_outstanding.clear();
        m_holdCheck.start();
        m_announcedWait = false;
        m_retry.start();
    }

    /// @brief Answers held requests that waited longer than the hold time with an error.
    void expireHeld()
    {
        QList<Held> keep;
        for (const Held &h : m_held) {
            if (!h.deadline.hasExpired()) {
                keep << h;
                continue;
            }
            for (auto it = h.ids.cbegin(); it != h.ids.cend(); ++it) {
                m_outstanding.remove(it.key());
                writeStdout(notConnectedError(
                        it.value(),
                        QStringLiteral("The application is not running (it may be restarting or "
                                       "have crashed); waited %1 s for it. "
                                       "Try again once it is back.")
                                .arg(m_policy.holdSeconds)));
            }
        }
        m_held = std::move(keep);
    }

    /// @brief Retries (if the policy allows) or exits with status 1.
    void onError(QLocalSocket::LocalSocketError error)
    {
        // A closed connection is handled by onDisconnected().
        if (m_socket.state() == QLocalSocket::ConnectedState
            || error == QLocalSocket::PeerClosedError)
            return;
        // Only "not there (yet)" is worth waiting for; a permission error won't go away.
        const bool transient = error == QLocalSocket::ServerNotFoundError
                || error == QLocalSocket::ConnectionRefusedError
                || error == QLocalSocket::SocketTimeoutError;
        const bool timedOut = !m_everConnected && m_policy.seconds > 0
                && m_waited.elapsed() >= qint64{ m_policy.seconds } * 1000;
        // After a successful connection, --reconnect keeps retrying for as long as the client is there.
        const bool retry = m_everConnected ? m_policy.reconnect : m_policy.retry;
        if (retry && transient && !timedOut) {
            if (!m_announcedWait) {
                (void)std::fprintf(stderr, "qtmcp-bridge: waiting for '%s' (%s)\n",
                                   qPrintable(m_name), qPrintable(m_socket.errorString()));
                m_announcedWait = true;
            }
            m_retry.start();
            return;
        }
        if (error == QLocalSocket::SocketAccessError) {
            (void)std::fprintf(
                    stderr,
                    "qtmcp-bridge: permission denied for '%s': the bridge must run as the "
                    "same user as the application (or as root)\n",
                    qPrintable(m_name));
            QCoreApplication::exit(1);
            return;
        }
        (void)std::fprintf(stderr, "qtmcp-bridge: cannot connect to '%s': %s\n", qPrintable(m_name),
                           qPrintable(m_socket.errorString()));
        QCoreApplication::exit(1);
    }

    /// @brief Copies complete lines from the socket to stdout and notes which requests were answered.
    void onReadyRead()
    {
        m_buffer += m_socket.readAll();
        const qsizetype lastNl = m_buffer.lastIndexOf('\n');
        if (lastNl < 0)
            return;
        const QByteArray complete = m_buffer.left(lastNl + 1);
        m_buffer.remove(0, lastNl + 1);
        QByteArray out;
        for (const QByteArray &line : complete.split('\n')) {
            if (line.isEmpty())
                continue;
            const QHash<QString, QJsonValue> ids = messageIds(line, false);
            if (ids.size() == 1 && m_ownIds.remove(ids.begin().key()))
                continue; // the answer to a replayed request: the client never asked
            for (auto it = ids.cbegin(); it != ids.cend(); ++it)
                m_outstanding.remove(it.key());
            out += line + '\n';
        }
        writeStdout(out);
        finishIfDone();
    }

    /// @brief Writes @p data to stdout and flushes it.
    static void writeStdout(const QByteArray &data)
    {
        if (data.isEmpty())
            return;
        (void)std::fwrite(data.constData(), 1, static_cast<size_t>(data.size()), stdout);
        (void)std::fflush(stdout);
    }

    /// @brief Exits once stdin is closed, everything was written and every request answered.
    void finishIfDone()
    {
        const bool delivered = m_socket.state() == QLocalSocket::ConnectedState
                && m_pending.isEmpty() && m_socket.bytesToWrite() == 0;
        if (m_stdinClosed && delivered && m_outstanding.isEmpty())
            QCoreApplication::exit(0);
    }

    /// @brief A line from stdin held while the application is away (--reconnect).
    struct Held
    {
        QByteArray line; ///< The line, newline included.
        QHash<QString, QJsonValue> ids; ///< Its requests' ids.
        QDeadlineTimer deadline; ///< When to give up on it.
    };

    QString m_name; ///< Server name or socket path.
    RetryPolicy m_policy; ///< Whether and how long to retry.
    QLocalSocket m_socket; ///< Connection to the application.
    QByteArray m_pending; ///< Stdin data received before the first connection.
    QList<Held> m_held; ///< Stdin lines received while reconnecting.
    QByteArray m_buffer; ///< Socket data not yet ending in a newline.
    QHash<QString, QJsonValue> m_outstanding; ///< Forwarded requests not yet answered, by idKey().
    QSet<QString> m_ownIds; ///< Ids of replayed requests whose answers are swallowed.
    Handshake m_handshake; ///< The client's session setup, for replaying.
    bool m_everConnected = false; ///< Whether the first connection succeeded.
    bool m_stdinClosed = false; ///< Whether stdin reached end of file.
    bool m_announcedWait = false; ///< Whether "waiting for ..." was printed.
    QTimer m_retry; ///< Delays connection retries.
    QTimer m_holdCheck; ///< Expires held lines while reconnecting.
    QElapsedTimer m_waited; ///< Time spent trying to connect.
};

} // namespace

/// @brief Connects to the local server and copies lines between it and stdin/stdout.
int main(int argc, char **argv)
{
    const QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("qtmcp-bridge"));

    QCommandLineParser parser;
    parser.setApplicationDescription(
            QStringLiteral("Bridge stdio to a QtMcp local socket server."));
    parser.addHelpOption();
    const QCommandLineOption waitOption(
            QStringLiteral("wait"), QStringLiteral("Keep retrying until the server is available."));
    const QCommandLineOption waitTimeoutOption(
            QStringLiteral("wait-timeout"),
            QStringLiteral("Like --wait, but give up after <seconds>."), QStringLiteral("seconds"));
    const QCommandLineOption reconnectOption(
            QStringLiteral("reconnect"),
            QStringLiteral("Keep running when the application exits, and reconnect when it is back "
                           "(implies --wait)."));
    parser.addOption(waitOption);
    parser.addOption(waitTimeoutOption);
    const QCommandLineOption holdOption(
            QStringLiteral("hold"),
            QStringLiteral("With --reconnect: how long to hold requests while the application is "
                           "away (default %1).")
                    .arg(kDefaultHoldSeconds),
            QStringLiteral("seconds"));
    parser.addOption(reconnectOption);
    parser.addOption(holdOption);
    parser.addPositionalArgument(QStringLiteral("name"),
                                 QStringLiteral("Local server name or socket path."));
    parser.process(app);
    if (parser.positionalArguments().size() != 1)
        parser.showHelp(2);

    RetryPolicy policy;
    policy.retry = parser.isSet(waitOption);
    if (parser.isSet(waitTimeoutOption)) {
        bool ok = false;
        policy.seconds = parser.value(waitTimeoutOption).toInt(&ok);
        if (!ok || policy.seconds < 0) {
            (void)std::fprintf(stderr, "qtmcp-bridge: --wait-timeout needs a number of seconds\n");
            return 2;
        }
        policy.retry = policy.seconds > 0; // 0 seconds: a single attempt
    }
    policy.reconnect = parser.isSet(reconnectOption);
    if (parser.isSet(holdOption)) {
        bool ok = false;
        policy.holdSeconds = parser.value(holdOption).toInt(&ok);
        if (!ok || policy.holdSeconds < 0 || policy.holdSeconds > 3600) {
            (void)std::fprintf(stderr,
                               "qtmcp-bridge: --hold needs a number of seconds (0 to 3600)\n");
            return 2;
        }
    }
    if (policy.reconnect && !parser.isSet(waitTimeoutOption))
        policy.retry = true;

    Bridge bridge(parser.positionalArguments().constFirst(), policy);

    // Portable blocking stdin reader; lines are handed to the main thread.
    std::thread reader([&bridge] {
        std::string line;
        while (std::getline(std::cin, line)) {
            QMetaObject::invokeMethod(
                    &bridge,
                    [&bridge, data = QByteArray::fromStdString(line) + '\n'] {
                        bridge.onStdinLine(data);
                    },
                    Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(
                &bridge, [&bridge] { bridge.onStdinClosed(); }, Qt::QueuedConnection);
    });
    reader.detach();

    bridge.start();
    const int rc = QCoreApplication::exec();
    (void)std::fflush(stdout);
    std::_Exit(rc); // the stdin thread may still be blocked in getline
}
