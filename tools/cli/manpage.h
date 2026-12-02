#pragma once

/// @file manpage.h
/// @brief The man pages of `sonde` and `sonde-bridge`, written from the command catalogue
///        (design 0036).

#include <QtCore/QString>

#include <optional>

namespace Sonde::Cli {

/// @brief The man page of @p program ("sonde" or "sonde-bridge"), in roff with the man
///        macros, or nothing for another program.
std::optional<QString> manPage(const QString &program);

} // namespace Sonde::Cli
