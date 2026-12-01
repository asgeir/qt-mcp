#pragma once

/// @file bridge.h
/// @brief The bridge between stdio and a Sonde local socket server: `sonde-bridge` runs it,
///        and so does `sonde bridge`, in its own process (design 0030). QtCore and QtNetwork
///        only, so `sonde-bridge` stays small enough for a container.

#include <QtCore/QString>

#include <optional>

namespace Sonde::Bridge {

/// @brief With --reconnect, how long a request sent while the application is away is held by
///        default, in seconds.
constexpr int kDefaultHoldSeconds = 15;
/// @brief The longest --hold allowed, in seconds.
constexpr int kMaxHoldSeconds = 3600;

/// @brief How long to keep retrying a failed connection, and whether to survive a
///        disconnection.
struct RetryPolicy
{
    bool retry = false; ///< Whether to retry at all.
    int seconds = 0; ///< Give up after this long; 0 means never.
    bool reconnect = false; ///< Whether to reconnect after the server closes the connection.
    int holdSeconds = kDefaultHoldSeconds; ///< With reconnect: how long to hold requests while
    ///< the server is away.
};

/// @brief The seconds in a --hold value: a number from 0 to kMaxHoldSeconds, or nothing.
std::optional<int> holdSeconds(const QString &text);

/// @brief Connects to the local server @p name and copies lines between it and stdin and
///        stdout, as @p policy says, until it is done.
///
/// Needs a QCoreApplication, and runs its event loop. A thread stays blocked reading stdin,
/// so the caller ends the process with std::_Exit() afterwards.
/// @return The exit status: 0 when done, 1 if the connection failed.
int run(const QString &name, const RetryPolicy &policy);

} // namespace Sonde::Bridge
