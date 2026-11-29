/// @file main.cpp
/// @brief qtmcp-bridge: exposes a QtMcp local-socket server as a stdio MCP server.

// qtmcp-bridge: exposes a QtMcp local-socket server as a stdio MCP server.
//
//   qtmcp-bridge [--wait | --wait-timeout SECONDS] <local server name or path>
//
// Lines read from stdin are forwarded to the socket and lines from the socket
// are written to stdout, so any stdio-only MCP client can talk to an
// application that called Server::listenLocal(). Diagnostics go to stderr.
//
// When stdin closes, the bridge still delivers everything it has read and
// waits (up to kDrainTimeoutMs) for the responses to the requests it passed
// on, so piping a fixed list of requests through it works.

#include <QtCore/QCommandLineParser>
#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSet>
#include <QtCore/QTimer>
#include <QtNetwork/QLocalSocket>

#include <cstdio>
#include <iostream>
#include <string>
#include <thread>

namespace {

/// @brief How often a waiting bridge retries the connection.
constexpr int kRetryIntervalMs = 500;
/// @brief After stdin closes, the longest the bridge waits for outstanding responses.
constexpr int kDrainTimeoutMs = 30000;

/// @brief The ids of the messages in a JSON-RPC line (one message or a batch) that are
///        requests (@p requests true: have a method) or responses (false: no method).
QStringList messageIds(const QByteArray &line, bool requests)
{
    const QJsonDocument doc = QJsonDocument::fromJson(line);
    const QJsonArray messages = doc.isArray() ? doc.array() : QJsonArray{doc.object()};
    QStringList ids;
    for (const auto &m : messages) {
        const QJsonObject o = m.toObject();
        if (o.contains(QStringLiteral("id")) && o.contains(QStringLiteral("method")) == requests)
            ids << QString::fromUtf8(QJsonDocument(QJsonArray{o.value(QStringLiteral("id"))}).toJson(QJsonDocument::Compact));
    }
    return ids;
}

/// @brief How long to keep retrying a failed connection.
struct RetryPolicy
{
    bool retry = false;  ///< Whether to retry at all.
    int seconds = 0;     ///< Give up after this long; 0 means never.
};

/// @brief Copies lines between stdin/stdout and a QLocalSocket.
class Bridge : public QObject
{
public:
    /// @brief A bridge to the local server @p name.
    Bridge(QString name, RetryPolicy policy)
        : m_name(std::move(name))
        , m_policy(policy)
    {
        m_retry.setSingleShot(true);
        m_retry.setInterval(kRetryIntervalMs);
        connect(&m_retry, &QTimer::timeout, this, &Bridge::connectNow);
        connect(&m_socket, &QLocalSocket::connected, this, &Bridge::onConnected);
        connect(&m_socket, &QLocalSocket::errorOccurred, this, &Bridge::onError);
        connect(&m_socket, &QLocalSocket::disconnected, this, [] {
            (void)std::fprintf(stderr, "qtmcp-bridge: server closed the connection\n");
            QCoreApplication::exit(0);
        });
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
        for (const QString &id : messageIds(line, true))
            m_outstanding.insert(id);
        if (m_socket.state() == QLocalSocket::ConnectedState) {
            m_socket.write(line);
        } else {
            m_pending += line;
        }
    }

    /// @brief Stdin reached end of file: finish once everything has been delivered and answered.
    void onStdinClosed()
    {
        m_stdinClosed = true;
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

    /// @brief Sends what arrived on stdin before the connection.
    void onConnected()
    {
        (void)std::fprintf(stderr, "qtmcp-bridge: connected to %s\n", qPrintable(m_socket.fullServerName()));
        if (!m_pending.isEmpty())
            m_socket.write(std::exchange(m_pending, {}));
        finishIfDone();
    }

    /// @brief Retries (if the policy allows) or exits with status 1.
    void onError(QLocalSocket::LocalSocketError error)
    {
        if (m_socket.state() == QLocalSocket::ConnectedState)
            return;
        // Only "not there (yet)" is worth waiting for; a permission error won't go away.
        const bool transient = error == QLocalSocket::ServerNotFoundError
            || error == QLocalSocket::ConnectionRefusedError || error == QLocalSocket::SocketTimeoutError;
        const bool timedOut = m_policy.seconds > 0 && m_waited.elapsed() >= qint64{m_policy.seconds} * 1000;
        if (m_policy.retry && transient && !timedOut) {
            if (!m_announcedWait) {
                (void)std::fprintf(stderr, "qtmcp-bridge: waiting for '%s' (%s)\n", qPrintable(m_name),
                                   qPrintable(m_socket.errorString()));
                m_announcedWait = true;
            }
            m_retry.start();
            return;
        }
        if (error == QLocalSocket::SocketAccessError) {
            (void)std::fprintf(stderr, "qtmcp-bridge: permission denied for '%s': the bridge must run as the "
                                       "same user as the application (or as root)\n", qPrintable(m_name));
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
        (void)std::fwrite(complete.constData(), 1, static_cast<size_t>(complete.size()), stdout);
        (void)std::fflush(stdout);
        for (const QByteArray &line : complete.split('\n')) {
            for (const QString &id : messageIds(line, false))
                m_outstanding.remove(id);
        }
        finishIfDone();
    }

    /// @brief Exits once stdin is closed, everything was written and every request answered.
    void finishIfDone()
    {
        const bool delivered = m_socket.state() == QLocalSocket::ConnectedState && m_pending.isEmpty()
            && m_socket.bytesToWrite() == 0;
        if (m_stdinClosed && delivered && m_outstanding.isEmpty())
            QCoreApplication::exit(0);
    }

    QString m_name;               ///< Server name or socket path.
    RetryPolicy m_policy;         ///< Whether and how long to retry.
    QLocalSocket m_socket;        ///< Connection to the application.
    QByteArray m_pending;         ///< Stdin data received before the connection.
    QByteArray m_buffer;          ///< Socket data not yet ending in a newline.
    QSet<QString> m_outstanding;  ///< Ids of forwarded requests not yet answered.
    bool m_stdinClosed = false;   ///< Whether stdin reached end of file.
    bool m_announcedWait = false; ///< Whether "waiting for ..." was printed.
    QTimer m_retry;               ///< Delays connection retries.
    QElapsedTimer m_waited;       ///< Time spent trying to connect.
};

} // namespace

/// @brief Connects to the local server and copies lines between it and stdin/stdout.
int main(int argc, char **argv)
{
    const QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("qtmcp-bridge"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Bridge stdio to a QtMcp local socket server."));
    parser.addHelpOption();
    const QCommandLineOption waitOption(QStringLiteral("wait"),
                                        QStringLiteral("Keep retrying until the server is available."));
    const QCommandLineOption waitTimeoutOption(QStringLiteral("wait-timeout"),
                                               QStringLiteral("Like --wait, but give up after <seconds>."),
                                               QStringLiteral("seconds"));
    parser.addOption(waitOption);
    parser.addOption(waitTimeoutOption);
    parser.addPositionalArgument(QStringLiteral("name"), QStringLiteral("Local server name or socket path."));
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

    Bridge bridge(parser.positionalArguments().constFirst(), policy);

    // Portable blocking stdin reader; lines are handed to the main thread.
    std::thread reader([&bridge] {
        std::string line;
        while (std::getline(std::cin, line)) {
            QMetaObject::invokeMethod(&bridge, [&bridge, data = QByteArray::fromStdString(line) + '\n'] {
                bridge.onStdinLine(data);
            }, Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(&bridge, [&bridge] { bridge.onStdinClosed(); }, Qt::QueuedConnection);
    });
    reader.detach();

    bridge.start();
    const int rc = QCoreApplication::exec();
    (void)std::fflush(stdout);
    std::_Exit(rc); // the stdin thread may still be blocked in getline
}
