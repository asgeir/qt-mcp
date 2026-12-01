#pragma once

/// @file bridgecommand.h
/// @brief `sonde bridge`: an MCP client's stdio connection to this checkout's application,
///        or to one in a container (`--docker`).

#include "client.h"

#include <QtCore/QStringList>

namespace Sonde::Cli {

/// @brief `sonde bridge` with the arguments after it in @p rest, on the project of
///        @p options. Doesn't return: the bridge runs until its client or the application
///        is done, and then `sonde` exits.
[[noreturn]] void bridgeCommand(const Options &options, const QStringList &rest);

} // namespace Sonde::Cli
