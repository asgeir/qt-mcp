#pragma once

/// @file environment_p.h
/// @brief Private: Sonde's environment variables, with the old QTMCP_ names still read until
///        0.6 (design 0026).

#include <sonde/sonde_core_export.h>

#include <QtCore/QString>
#include <QtCore/QStringList>

namespace Sonde::Environment {

/// @brief The value of environment variable @p name (`SONDE_...`), or, if that isn't set, of
///        its old name (`QTMCP_...`), with a warning the first time. Empty if neither is set.
SONDE_CORE_EXPORT QString string(const char *name);

/// @brief Whether @p name, or its old name, is set.
SONDE_CORE_EXPORT bool isSet(const char *name);

/// @brief string() as an integer, or 0 if it isn't one (as qEnvironmentVariableIntValue()).
SONDE_CORE_EXPORT int intValue(const char *name);

/// @brief One line for each old name read so far, saying what to set instead: for app_info.
SONDE_CORE_EXPORT QStringList oldNamesInUse();

} // namespace Sonde::Environment
