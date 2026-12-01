/// @file replaceprocess.cpp
/// @brief Handing the terminal over to another program (design 0030).

#include "replaceprocess.h"

#include "common.h"

#include <QtCore/QProcess>
#include <QtCore/qlogging.h>

#include <cstdio>

#ifndef Q_OS_WIN
#  include <QtCore/QList>

#  include <cerrno>
#  include <unistd.h>

#  include <vector>
#endif

namespace Sonde::Cli {

void replaceProcess(const QString &program, const QStringList &args)
{
    static_cast<void>(std::fflush(stdout));
    static_cast<void>(std::fflush(stderr));
#ifdef Q_OS_WIN
    QProcess process;
    process.setProcessChannelMode(QProcess::ForwardedChannels);
    process.setInputChannelMode(QProcess::ForwardedInputChannel);
    process.start(program, args);
    if (!process.waitForStarted(-1))
        fail(QStringLiteral("cannot run %1: %2").arg(program, process.errorString()), 1);
    process.waitForFinished(-1);
    exitWith(process.exitStatus() == QProcess::NormalExit ? process.exitCode() : 1);
#else
    QList<QByteArray> encoded{ program.toLocal8Bit() };
    for (const QString &arg : args)
        encoded.append(arg.toLocal8Bit());
    std::vector<char *> argv;
    argv.reserve(static_cast<size_t>(encoded.size()) + 1);
    for (QByteArray &arg : encoded)
        argv.push_back(arg.data());
    argv.push_back(nullptr);
    ::execvp(argv.front(), argv.data());
    fail(QStringLiteral("cannot run %1: %2").arg(program, qt_error_string(errno)), 1);
#endif
}

} // namespace Sonde::Cli
