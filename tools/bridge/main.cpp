/// @file main.cpp
/// @brief qtmcp-bridge: exposes a QtMcp local-socket server as a stdio MCP server.

// qtmcp-bridge: exposes a QtMcp local-socket server as a stdio MCP server.
//
//   qtmcp-bridge [--wait | --wait-timeout SECONDS] <local server name or path>
//
// Lines read from stdin are forwarded to the socket and lines from the socket
// are written to stdout, so any stdio-only MCP client can talk to an
// application that called Server::listenLocal(). Diagnostics go to stderr.

#include <QtCore/QCommandLineParser>
#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QTimer>
#include <QtNetwork/QLocalSocket>

#include <cstdio>
#include <iostream>
#include <string>
#include <thread>

/// @brief Connects to the local server and copies lines between it and stdin/stdout.
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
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
    const QString name = parser.positionalArguments().constFirst();
    bool timeoutOk = true;
    const int waitSeconds = parser.isSet(waitTimeoutOption) ? parser.value(waitTimeoutOption).toInt(&timeoutOk) : 0;
    if (!timeoutOk || waitSeconds < 0) {
        (void)std::fprintf(stderr, "qtmcp-bridge: --wait-timeout needs a number of seconds\n");
        return 2;
    }
    const bool hasTimeout = parser.isSet(waitTimeoutOption);
    const bool wait = parser.isSet(waitOption) || hasTimeout;

    QLocalSocket socket;
    QByteArray pendingInput;   // stdin data received before the socket connected
    QByteArray socketBuffer;

    const auto connectNow = [&] { socket.connectToServer(name); };

    QTimer retry;
    retry.setSingleShot(true);
    retry.setInterval(500);
    QElapsedTimer waited;
    waited.start();
    QObject::connect(&retry, &QTimer::timeout, connectNow);

    QObject::connect(&socket, &QLocalSocket::connected, [&] {
        (void)std::fprintf(stderr, "qtmcp-bridge: connected to %s\n", qPrintable(socket.fullServerName()));
        if (!pendingInput.isEmpty())
            socket.write(std::exchange(pendingInput, {}));
    });
    QObject::connect(&socket, &QLocalSocket::errorOccurred, [&](QLocalSocket::LocalSocketError) {
        if (socket.state() == QLocalSocket::ConnectedState)
            return;
        const bool canRetry = wait && (!hasTimeout || waited.elapsed() < static_cast<qint64>(waitSeconds) * 1000);
        if (canRetry) {
            retry.start();
            return;
        }
        (void)std::fprintf(stderr, "qtmcp-bridge: cannot connect to '%s': %s\n", qPrintable(name),
                     qPrintable(socket.errorString()));
        QCoreApplication::exit(1);
    });
    QObject::connect(&socket, &QLocalSocket::disconnected, [&] {
        (void)std::fprintf(stderr, "qtmcp-bridge: server closed the connection\n");
        QCoreApplication::exit(0);
    });
    QObject::connect(&socket, &QLocalSocket::readyRead, [&] {
        socketBuffer += socket.readAll();
        const qsizetype lastNl = socketBuffer.lastIndexOf('\n');
        if (lastNl < 0)
            return;
        (void)std::fwrite(socketBuffer.constData(), 1, static_cast<size_t>(lastNl + 1), stdout);
        (void)std::fflush(stdout);
        socketBuffer.remove(0, lastNl + 1);
    });

    // Portable blocking stdin reader; lines are handed to the main thread.
    std::thread reader([&app, &socket, &pendingInput] {
        std::string line;
        while (std::getline(std::cin, line)) {
            const QByteArray data = QByteArray::fromStdString(line) + '\n';
            QMetaObject::invokeMethod(&app, [&socket, &pendingInput, data] {
                if (socket.state() == QLocalSocket::ConnectedState) {
                    socket.write(data);
                } else {
                    pendingInput += data;
}
            }, Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(&app, [] { QCoreApplication::exit(0); }, Qt::QueuedConnection);
    });
    reader.detach();

    // Connect from inside the event loop so an immediate failure can exit() it.
    QTimer::singleShot(0, &app, connectNow);
    const int rc = QCoreApplication::exec();
    (void)std::fflush(stdout);
    std::_Exit(rc); // the stdin thread may still be blocked in getline
}
