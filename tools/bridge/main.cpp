/// @file main.cpp
/// @brief sonde-bridge: exposes a Sonde local-socket server as a stdio MCP server.

// sonde-bridge [--wait | --wait-timeout SECONDS] [--reconnect [--hold SECONDS]] <local server name or path>
//
// The bridge itself is in bridge.cpp, which `sonde bridge` runs too (design 0030).

#include "bridge.h"

#include <QtCore/QCommandLineParser>
#include <QtCore/QCoreApplication>

#include <cstdio>
#include <cstdlib>

using namespace Sonde::Bridge;

/// @brief Connects to the local server and copies lines between it and stdin/stdout.
int main(int argc, char **argv)
{
    const QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("sonde-bridge"));

    QCommandLineParser parser;
    parser.setApplicationDescription(
            QStringLiteral("Bridge stdio to a Sonde local socket server."));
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
            (void)std::fprintf(stderr, "sonde-bridge: --wait-timeout needs a number of seconds\n");
            return 2;
        }
        policy.retry = policy.seconds > 0; // 0 seconds: a single attempt
    }
    policy.reconnect = parser.isSet(reconnectOption);
    if (parser.isSet(holdOption)) {
        const std::optional<int> hold = holdSeconds(parser.value(holdOption));
        if (!hold) {
            (void)std::fprintf(stderr,
                               "sonde-bridge: --hold needs a number of seconds (0 to 3600)\n");
            return 2;
        }
        policy.holdSeconds = *hold;
    }
    if (policy.reconnect && !parser.isSet(waitTimeoutOption))
        policy.retry = true;

    // _Exit: the thread reading stdin may still be blocked.
    std::_Exit(run(parser.positionalArguments().constFirst(), policy));
}
