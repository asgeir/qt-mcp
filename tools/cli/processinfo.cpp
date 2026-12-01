/// @file processinfo.cpp
/// @brief Whether a pid is still the process `sonde` started: when it started, and whether
///        it is alive (design 0030).

#include "processes.h"

#include <QtCore/QDateTime>
#include <QtCore/QLocale>

#if defined(Q_OS_WIN)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#else
#  include <csignal>
#  include <sys/types.h>
#  if defined(Q_OS_LINUX)
#    include <QtCore/QFile>
#    include <unistd.h>
#  elif defined(Q_OS_MACOS)
#    include <libproc.h>
#    include <sys/proc.h>
#    include <sys/proc_info.h>
#  else
#    include <QtCore/QProcess>
#  endif
#endif

#include <optional>

namespace Sonde::Cli {

namespace {

#ifndef Q_OS_WIN

/// @brief @p secs since the epoch as `ps -o lstart=` shows it: local time, in the C locale,
///        "Tue Dec  1 13:04:05 2026".
[[maybe_unused]] QString lstart(qint64 secs)
{
    const QDateTime t = QDateTime::fromSecsSinceEpoch(secs);
    const QLocale c = QLocale::c();
    return QStringLiteral("%1 %2 %3")
            .arg(c.toString(t, QStringLiteral("ddd MMM")),
                 QStringLiteral("%1").arg(t.date().day(), 2, 10, QLatin1Char(' ')),
                 c.toString(t, QStringLiteral("HH:mm:ss yyyy")));
}

#endif

/// @brief What `sonde` knows of a process: when it started, and whether it is a zombie.
struct ProcessInfo
{
    QString started; ///< When it started, as processStartTime() gives it.
    bool zombie = false; ///< Whether it has exited, and not been reaped yet.
};

#if defined(Q_OS_WIN)

/// @brief Process @p pid's creation time, or nothing if it can't be opened.
std::optional<ProcessInfo> info(qint64 pid)
{
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
    if (process == nullptr)
        return std::nullopt;
    FILETIME created{ };
    FILETIME exited{ };
    FILETIME kernel{ };
    FILETIME user{ };
    ProcessInfo out;
    if (GetProcessTimes(process, &created, &exited, &kernel, &user)) {
        out.started =
                QString::number((quint64{ created.dwHighDateTime } << 32U) | created.dwLowDateTime);
    }
    DWORD code = 0;
    out.zombie = !GetExitCodeProcess(process, &code) || code != STILL_ACTIVE;
    CloseHandle(process);
    return out;
}

#elif defined(Q_OS_LINUX)

/// @brief The boot time, in seconds since the epoch, from /proc/stat.
qint64 bootTime()
{
    QFile f(QStringLiteral("/proc/stat"));
    if (!f.open(QIODevice::ReadOnly))
        return 0;
    for (const QByteArray &line : f.readAll().split('\n')) {
        if (line.startsWith("btime "))
            return line.mid(6).trimmed().toLongLong();
    }
    return 0;
}

/// @brief Process @p pid's state and start, from /proc/<pid>/stat, as ps reads them.
std::optional<ProcessInfo> info(qint64 pid)
{
    QFile f(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!f.open(QIODevice::ReadOnly))
        return std::nullopt;
    const QByteArray text = f.readAll();
    // After the command's name, which may hold spaces and parentheses: the state, then from
    // the fourth field on; the start time (in clock ticks after boot) is the 22nd.
    const QList<QByteArray> fields = text.mid(text.lastIndexOf(')') + 2).split(' ');
    constexpr qsizetype kStartTime = 22 - 3;
    if (fields.size() <= kStartTime)
        return std::nullopt;
    const long hz = sysconf(_SC_CLK_TCK);
    ProcessInfo out;
    out.zombie = fields.at(0) == "Z" || fields.at(0) == "X";
    if (hz > 0)
        out.started = lstart(bootTime() + fields.at(kStartTime).toLongLong() / hz);
    return out;
}

#elif defined(Q_OS_MACOS)

/// @brief Process @p pid's state and start, from proc_pidinfo().
std::optional<ProcessInfo> info(qint64 pid)
{
    proc_bsdinfo bsd{ };
    if (proc_pidinfo(static_cast<int>(pid), PROC_PIDTBSDINFO, 0, &bsd, PROC_PIDTBSDINFO_SIZE)
        != PROC_PIDTBSDINFO_SIZE) {
        return std::nullopt;
    }
    return ProcessInfo{ lstart(static_cast<qint64>(bsd.pbi_start_tvsec)), bsd.pbi_status == SZOMB };
}

#else

/// @brief Process @p pid's state and start, from ps, as the Python `sonde` read them.
std::optional<ProcessInfo> info(qint64 pid)
{
    const auto ps = [pid](const QString &field) {
        QProcess p;
        p.start(QStringLiteral("ps"),
                { QStringLiteral("-o"), field, QStringLiteral("-p"), QString::number(pid) });
        p.waitForFinished(-1);
        return QString::fromLocal8Bit(p.readAllStandardOutput()).trimmed();
    };
    const QString state = ps(QStringLiteral("stat="));
    if (state.isEmpty())
        return std::nullopt;
    return ProcessInfo{ ps(QStringLiteral("lstart=")), state.startsWith(u'Z') };
}

#endif

} // namespace

QString processStartTime(qint64 pid)
{
    const auto found = info(pid);
    return found ? found->started : QString();
}

bool processAlive(qint64 pid)
{
    if (pid <= 0)
        return false;
#ifndef Q_OS_WIN
    // Not there, or another user's process: either way not ours.
    if (::kill(static_cast<pid_t>(pid), 0) != 0)
        return false;
#endif
    const auto found = info(pid);
    return found && !found->zombie;
}

} // namespace Sonde::Cli
