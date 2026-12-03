#pragma once

/// @file bridge.h
/// @brief The bridge between stdio and a Sonde local socket server: `sonde-bridge` runs it,
///        and so does `sonde bridge`, in its own process (design 0030). QtCore and QtNetwork
///        only, so `sonde-bridge` stays small enough for a container.

#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include <optional>
#include <utility>

namespace Sonde::Bridge {

/// @brief With --reconnect, how long a request sent while the application is away is held by
///        default, in seconds.
constexpr int kDefaultHoldSeconds = 15;
/// @brief The longest --hold allowed, in seconds.
constexpr int kMaxHoldSeconds = 3600;
/// @brief How long a waiting bridge lets the application answer the client's initialize
///        before it answers itself, by default, in seconds (design 0038).
constexpr int kDefaultAnswerAfterSeconds = 2;

/// @brief How long to keep retrying a failed connection, and whether to survive a
///        disconnection.
struct RetryPolicy
{
    bool retry = false; ///< Whether to retry at all.
    int seconds = 0; ///< Give up after this long; 0 means never.
    bool reconnect = false; ///< Whether to reconnect after the server closes the connection.
    int holdSeconds = kDefaultHoldSeconds; ///< With reconnect: how long to hold requests while
    ///< the server is away.
    int answerAfterSeconds = kDefaultAnswerAfterSeconds; ///< When retrying: how long before
    ///< the bridge answers initialize itself, while the server isn't there (design 0038).
};

/// @brief One of sonde-bridge's command-line options, as its parser and sonde's man page for
///        it describe it (design 0036).
struct OptionDoc
{
    QString name; ///< The long name, without "--": "wait-timeout".
    QString valueName; ///< What its value is called, or empty for a flag: "seconds".
    QString description; ///< What it does.
};

/// @brief sonde-bridge's options, in the order its help lists them.
QList<OptionDoc> commandLineOptions();
/// @brief One line on what sonde-bridge does.
QString commandLineDescription();
/// @brief Its argument's name and description: the local server.
std::pair<QString, QString> commandLineArgument();

/// @brief The seconds in a --hold or --answer-after value: a number from 0 to
///        kMaxHoldSeconds, or nothing.
std::optional<int> holdSeconds(const QString &text);

/// @brief The MCP protocol versions the bridge may answer initialize with itself, newest
///        first: those every Sonde 1.x server speaks.
QStringList protocolVersions();

/// @brief Connects to the local server @p name and copies lines between it and stdin and
///        stdout, as @p policy says, until it is done.
///
/// Needs a QCoreApplication, and runs its event loop. A thread stays blocked reading stdin,
/// so the caller ends the process with std::_Exit() afterwards.
/// @return The exit status: 0 when done, 1 if the connection failed.
int run(const QString &name, const RetryPolicy &policy);

} // namespace Sonde::Bridge
