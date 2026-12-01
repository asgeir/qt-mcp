#pragma once

/// @file replaceprocess.h
/// @brief Handing the terminal over to another program, as Python's os.exec*() did.

#include <QtCore/QString>
#include <QtCore/QStringList>

namespace Sonde::Cli {

/// @brief Runs @p program (a path, or a name looked up on PATH) with @p args in `sonde`'s
///        place, with its standard input, output and error. On POSIX `sonde` becomes it
///        (execvp); on Windows, which can't do that, `sonde` runs it and exits with its exit
///        status. Fails (status 1) if it can't be run.
[[noreturn]] void replaceProcess(const QString &program, const QStringList &args);

} // namespace Sonde::Cli
