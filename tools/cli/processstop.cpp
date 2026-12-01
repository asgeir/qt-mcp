/// @file processstop.cpp
/// @brief Stopping the application and what it started (design 0030).

#include "processes.h"

#ifndef Q_OS_WIN
#  include <csignal>
#  include <sys/types.h>
#endif

namespace Sonde::Cli {

bool signalGroup(qint64 pid, bool kill)
{
#ifdef Q_OS_WIN
    // There are no signals: end the process and the ones it started (taskkill /T), at once.
    Q_UNUSED(kill)
    QProcess taskkill;
    taskkill.start(QStringLiteral("taskkill"),
                   { QStringLiteral("/PID"), QString::number(pid), QStringLiteral("/T"),
                     QStringLiteral("/F") });
    return taskkill.waitForFinished(-1) && taskkill.exitStatus() == QProcess::NormalExit
            && taskkill.exitCode() == 0;
#else
    // The whole group: the application and anything it started. Its group is its pid, as it
    // was started in a session of its own.
    return ::killpg(static_cast<pid_t>(pid), kill ? SIGKILL : SIGTERM) == 0;
#endif
}

} // namespace Sonde::Cli
