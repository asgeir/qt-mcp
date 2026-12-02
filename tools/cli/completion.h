#pragma once

/// @file completion.h
/// @brief Shell completion for `sonde` and `sonde-bridge` (design 0036): the scripts, written
///        from the command catalogue, and what they ask `sonde` for.

#include "client.h"

#include <QtCore/QString>
#include <QtCore/QStringList>

#include <optional>

namespace Sonde::Cli {

/// @brief The completion script for @p shell ("bash" or "zsh"), or nothing for another shell.
std::optional<QString> completionScript(const QString &shell);

/// @brief `sonde completion bash|zsh`: prints the script.
void completionCommand(const QStringList &args);

/// @brief `sonde __complete tools|templates [--user]|containers`: prints the candidates one
///        per line. Waits at most a second, and prints nothing, without an error, if they
///        can't be found.
void completeCommand(const Options &options, const QStringList &args);

} // namespace Sonde::Cli
