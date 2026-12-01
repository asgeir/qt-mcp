#pragma once

/// @file migrate.h
/// @brief `sonde migrate`: moving a project's files from the names before 0.5 (design 0028).

#include <QtCore/QString>

namespace Sonde::Cli {

/// @brief `sonde migrate`: moves the files of the project of @p explicitConfig (`--config`),
///        or else the first one here or above, to `.sonde/`.
void migrate(const QString &explicitConfig);

} // namespace Sonde::Cli
