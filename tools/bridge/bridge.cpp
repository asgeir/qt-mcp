/// @file bridge.cpp
/// @brief The bridge between stdio and a Sonde local socket server, which `sonde-bridge` and
///        `sonde bridge` both run (design 0030).

// sonde-bridge: exposes a Sonde local-socket server as a stdio MCP server.
//
//   sonde-bridge [--wait | --wait-timeout SECONDS] [--reconnect [--hold SECONDS]] <local server name or path>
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
//
// A bridge that waits (--wait, --reconnect) and still has no application when the client
// has waited --answer-after seconds (2) for its initialize answers the client itself, with
// no tools (design 0038). When the application comes, it replays the handshake as after a
// restart, and the client fetches the application's tools on tools/list_changed.

#include "bridge.h"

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

namespace Sonde::Bridge {

namespace {

/// @brief How often a waiting bridge retries the connection.
constexpr int kRetryIntervalMs = 500;
/// @brief After stdin closes, the longest the bridge waits for outstanding responses.
constexpr int kDrainTimeoutMs = 30000;
/// @brief JSON-RPC error code for "the application is not connected" (server-defined range).
constexpr int kNotConnectedCode = -32000;
/// @brief Prefix of the ids the bridge uses for its own (replayed) requests.
constexpr QLatin1StringView kOwnIdPrefix("sonde-bridge:");

/// @brief What the bridge tells the client while it answers for an application that isn't
///        running yet (design 0038, decision 4).
constexpr QLatin1StringView kWaitingInstructions(
        "The application isn't running yet, so this server has no tools. Start it (with "
        "`sonde start`, or as your project does); its tools appear here once it is up. Then "
        "`sonde describe` prints the application's full instructions: read them before using "
        "the tools.");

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
        m_initializeKey = idKey(kOwnIdPrefix + QString::number(m_nextId));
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

    /// @brief The key of the replayed initialize's id (see idKey()), once replay() has run.
    QString initializeKey() const { return m_initializeKey; }

    /// @brief The protocol version the client asked for in its initialize.
    QString requestedVersion() const
    {
        return m_initialize.value(QStringLiteral("protocolVersion")).toString();
    }

private:
    QString m_initializeKey; ///< idKey() of the last replayed initialize.
    QJsonObject m_initialize; ///< Params of the client's initialize.
    bool m_initialized = false; ///< Whether it sent notifications/initialized.
    QJsonObject m_logLevel; ///< Params of its last logging/setLevel.
    QSet<QString> m_subscriptions; ///< Resources it subscribed to.
    int m_nextId = 0; ///< Counter for the bridge's own request ids.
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
        m_answerTimer.setSingleShot(true);
        connect(&m_answerTimer, &QTimer::timeout, this, &Bridge::answerEarly);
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
        bool initialize = false;
        for (const QJsonObject &m : messagesIn(line)) {
            m_handshake.observe(m);
            initialize = initialize
                    || m.value(QStringLiteral("method")).toString()
                            == QLatin1StringView("initialize");
        }
        if (m_socket.state() == QLocalSocket::ConnectedState) {
            m_socket.write(line);
        } else if (m_answeredEarly) {
            answerLocally(line); // the application isn't there yet (design 0038)
        } else if (m_everConnected) {
            m_held.append({ line, ids,
                            QDeadlineTimer(qint64{ m_policy.holdSeconds } * 1000) }); // restarting
        } else {
            m_pending += line;
            if (initialize && m_policy.retry && !m_answerTimer.isActive())
                m_answerTimer.start(m_policy.answerAfterSeconds * 1000);
        }
    }

    /// @brief Stdin reached end of file: finish once everything has been delivered and answered.
    void onStdinClosed()
    {
        m_stdinClosed = true;
        if (m_answeredEarly) {
            QCoreApplication::exit(0); // everything was answered here; the application never came
            return;
        }
        if (m_everConnected && m_socket.state() != QLocalSocket::ConnectedState) {
            // Reconnecting, and the client has gone: answer what is held, then stop.
            for (Held &h : m_held)
                h.deadline = QDeadlineTimer(0);
            expireHeld();
            QCoreApplication::exit(0);
            return;
        }
        QTimer::singleShot(kDrainTimeoutMs, this, [this] {
            (void)std::fprintf(stderr, "sonde-bridge: gave up waiting for %lld response(s)\n",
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
        (void)std::fprintf(stderr, "sonde-bridge: %s %s\n",
                           m_everConnected ? "reconnected to" : "connected to",
                           qPrintable(m_socket.fullServerName()));
        // After answering the client itself, the application is set up as after a restart.
        const bool reconnected = m_everConnected || m_answeredEarly;
        m_everConnected = true;
        m_answeredEarly = false;
        m_answerTimer.stop();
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

    /// @brief The application didn't come in time for the client's initialize: answer the
    ///        client here, and go on answering it until the application connects (design 0038).
    void answerEarly()
    {
        if (m_socket.state() == QLocalSocket::ConnectedState)
            return;
        (void)std::fprintf(stderr,
                           "sonde-bridge: answering the client until the application is there\n");
        m_answeredEarly = true;
        answerLocally(std::exchange(m_pending, { }));
        if (m_stdinClosed)
            QCoreApplication::exit(0);
    }

    /// @brief Answers the requests in @p lines as a server with no tools would.
    void answerLocally(const QByteArray &lines)
    {
        QByteArray out;
        for (const QByteArray &line : lines.split('\n')) {
            for (const QJsonObject &m : messagesIn(line)) {
                if (!m.contains(QStringLiteral("method")) || !m.contains(QStringLiteral("id")))
                    continue; // a notification, or the client's answer to a request
                m_outstanding.remove(idKey(m.value(QStringLiteral("id"))));
                out += localAnswer(m);
            }
        }
        writeStdout(out);
    }

    /// @brief The answer to request @p m from a server with no tools, no resources, and
    ///        instructions saying why.
    QByteArray localAnswer(const QJsonObject &m)
    {
        const QJsonValue id = m.value(QStringLiteral("id"));
        const QString method = m.value(QStringLiteral("method")).toString();
        QJsonObject result;
        if (method == QLatin1StringView("initialize")) {
            const QStringList versions = protocolVersions();
            const QString asked = m_handshake.requestedVersion();
            m_answeredVersion = versions.contains(asked) ? asked : versions.constFirst();
            result = {
                { QStringLiteral("protocolVersion"), m_answeredVersion },
                { QStringLiteral("capabilities"),
                  QJsonObject{ { QStringLiteral("tools"),
                                 QJsonObject{ { QStringLiteral("listChanged"), true } } },
                               { QStringLiteral("resources"),
                                 QJsonObject{ { QStringLiteral("subscribe"), true },
                                              { QStringLiteral("listChanged"), true } } },
                               { QStringLiteral("logging"), QJsonObject() } } },
                { QStringLiteral("serverInfo"),
                  QJsonObject{
                          { QStringLiteral("name"), QStringLiteral("sonde-bridge") },
                          { QStringLiteral("version"), QStringLiteral(SONDE_BRIDGE_VERSION) } } },
                { QStringLiteral("instructions"), QString(kWaitingInstructions) },
            };
        } else if (method == QLatin1StringView("tools/list")) {
            result = { { QStringLiteral("tools"), QJsonArray() } };
        } else if (method == QLatin1StringView("resources/list")) {
            result = { { QStringLiteral("resources"), QJsonArray() } };
        } else if (method == QLatin1StringView("resources/templates/list")) {
            result = { { QStringLiteral("resourceTemplates"), QJsonArray() } };
        } else if (method != QLatin1StringView("ping")
                   && method != QLatin1StringView("logging/setLevel")
                   && method != QLatin1StringView("resources/subscribe")
                   && method != QLatin1StringView("resources/unsubscribe")) {
            return notConnectedError(id,
                                     QStringLiteral("The application isn't running yet; start "
                                                    "it, and its tools appear in this server's "
                                                    "list."));
        }
        return jsonLine({ { QStringLiteral("jsonrpc"), QStringLiteral("2.0") },
                          { QStringLiteral("id"), id },
                          { QStringLiteral("result"), result } });
    }

    /// @brief Says on stderr if the application answered the replayed initialize, @p line,
    ///        with another protocol version than the bridge gave the client.
    void checkVersion(const QByteArray &line)
    {
        if (m_answeredVersion.isEmpty())
            return;
        const QString version = QJsonDocument::fromJson(line)
                                        .object()
                                        .value(QStringLiteral("result"))
                                        .toObject()
                                        .value(QStringLiteral("protocolVersion"))
                                        .toString();
        if (!version.isEmpty() && version != m_answeredVersion) {
            (void)std::fprintf(stderr,
                               "sonde-bridge: the application speaks protocol %s; the client "
                               "was told %s\n",
                               qPrintable(version), qPrintable(m_answeredVersion));
        }
        m_answeredVersion.clear();
    }

    /// @brief The server closed the connection: exit, or (with --reconnect) answer what was
    ///        left unanswered and start waiting for the application to come back.
    void onDisconnected()
    {
        if (!m_policy.reconnect || m_stdinClosed) {
            (void)std::fprintf(stderr, "sonde-bridge: server closed the connection\n");
            QCoreApplication::exit(0);
            return;
        }
        (void)std::fprintf(
                stderr,
                "sonde-bridge: server closed the connection; waiting for it to come back\n");
        m_buffer.clear();
        m_ownIds.clear();
        for (auto it = m_outstanding.cbegin(); it != m_outstanding.cend(); ++it) {
            writeStdout(notConnectedError(
                    it.value(),
                    QStringLiteral("The application closed the connection before answering (it "
                                   "exited, crashed or is restarting). "
                                   "sonde-bridge reconnects when it is back; send the request "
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
                (void)std::fprintf(stderr, "sonde-bridge: waiting for '%s' (%s)\n",
                                   qPrintable(m_name), qPrintable(m_socket.errorString()));
                m_announcedWait = true;
            }
            m_retry.start();
            return;
        }
        if (error == QLocalSocket::SocketAccessError) {
            (void)std::fprintf(
                    stderr,
                    "sonde-bridge: permission denied for '%s': the bridge must run as the "
                    "same user as the application (or as root)\n",
                    qPrintable(m_name));
            QCoreApplication::exit(1);
            return;
        }
        (void)std::fprintf(stderr, "sonde-bridge: cannot connect to '%s': %s\n", qPrintable(m_name),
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
            if (ids.size() == 1 && m_ownIds.remove(ids.begin().key())) {
                if (ids.begin().key() == m_handshake.initializeKey())
                    checkVersion(line);
                continue; // the answer to a replayed request: the client never asked
            }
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
    bool m_answeredEarly = false; ///< Whether the bridge answers the client itself, until the
    ///< application connects (design 0038).
    QString m_answeredVersion; ///< The protocol version the bridge gave the client, until the
    ///< application's answer to the replayed initialize is checked.
    QTimer m_answerTimer; ///< Fires when the client has waited long enough for initialize.
    QTimer m_retry; ///< Delays connection retries.
    QTimer m_holdCheck; ///< Expires held lines while reconnecting.
    QElapsedTimer m_waited; ///< Time spent trying to connect.
};

} // namespace

QList<OptionDoc> commandLineOptions()
{
    return {
        { QStringLiteral("wait"),
          { },
          QStringLiteral("Keep retrying until the server is available.") },
        { QStringLiteral("wait-timeout"), QStringLiteral("seconds"),
          QStringLiteral("Like --wait, but give up after <seconds>.") },
        { QStringLiteral("reconnect"),
          { },
          QStringLiteral("Keep running when the application exits, and reconnect when it is back "
                         "(implies --wait).") },
        { QStringLiteral("answer-after"), QStringLiteral("seconds"),
          QStringLiteral("When waiting: answer the client's initialize after <seconds>, with no "
                         "tools until the application is there (default %1).")
                  .arg(kDefaultAnswerAfterSeconds) },
        { QStringLiteral("hold"), QStringLiteral("seconds"),
          QStringLiteral("With --reconnect: how long to hold requests while the application is "
                         "away (default %1).")
                  .arg(kDefaultHoldSeconds) },
    };
}

QString commandLineDescription()
{
    return QStringLiteral("Bridge stdio to a Sonde local socket server.");
}

std::pair<QString, QString> commandLineArgument()
{
    return { QStringLiteral("name"), QStringLiteral("Local server name or socket path.") };
}

QStringList protocolVersions()
{
    // Every Sonde 1.x server speaks these (tests/cli checks the server still does).
    return { QStringLiteral("2025-11-25"), QStringLiteral("2025-06-18"),
             QStringLiteral("2025-03-26"), QStringLiteral("2024-11-05") };
}

std::optional<int> holdSeconds(const QString &text)
{
    bool ok = false;
    const int seconds = text.toInt(&ok);
    if (!ok || seconds < 0 || seconds > kMaxHoldSeconds)
        return std::nullopt;
    return seconds;
}

int run(const QString &name, const RetryPolicy &policy)
{
    Bridge bridge(name, policy);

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
    return rc;
}

} // namespace Sonde::Bridge
