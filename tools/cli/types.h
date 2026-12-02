#pragma once

/// @file types.h
/// @brief `sonde types`: TypeScript declarations of the tools and helpers a repro script has
///        (design 0035), for an editor.

#include "client.h"

#include <QtCore/QJsonArray>
#include <QtCore/QString>
#include <QtCore/QStringList>

namespace Sonde::Cli {

/// @brief The declarations for the tools in @p tools (as tools/list gives them) and the
///        helpers of `sonde run`.
QString scriptDeclarations(const QJsonArray &tools);

/// @brief `sonde types`: prints the declarations for the running application's tools.
void typesCommand(const Options &options, const QStringList &args);

} // namespace Sonde::Cli
