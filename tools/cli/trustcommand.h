#pragma once

/// @file trustcommand.h
/// @brief `sonde trust`: trusting the QML templates and components of a library (design 0023).

#include <QtCore/QString>
#include <QtCore/QStringList>

namespace Sonde::Cli {

/// @brief The file name @p name refers to in a library, relative to it: a path as it is
///        (with a '/'), a component's file (a name starting with a capital), or else a
///        template's.
QString libraryRelativePath(const QString &name);

/// @brief How the application names the file at @p relative in its library: a template by
///        its name, any other file by its path.
QString libraryFileName(const QString &relative);

/// @brief What `sonde trust` was asked to do.
struct TrustRequest
{
    QStringList names; ///< The templates or components named.
    bool user = false; ///< `--user`: the user library instead of the project's.
    bool all = false; ///< `--all`: every file in the library.
    bool list = false; ///< `--list`: show what is trusted.
    bool revoke = false; ///< `--revoke`: stop trusting the named files.
};

/// @brief `sonde trust` with the arguments @p args, as argparse read them.
TrustRequest parseTrustArguments(const QStringList &args);

/// @brief `sonde trust`: does what @p request asks.
void trustCommand(const TrustRequest &request);

} // namespace Sonde::Cli
