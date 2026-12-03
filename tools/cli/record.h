#pragma once

/// @file record.h
/// @brief `sonde record`: a person's input, recorded as a repro script (design 0035, phase 2).

#include "client.h"

#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtCore/QStringList>

namespace Sonde::Cli {

/// @brief The JavaScript for the recording @p recording (what `sonde/recordStop` returns),
///        made on @p date, starting the application first if @p restarted.
QString recordedScript(const QJsonObject &recording, const QString &date, bool restarted);

/// @brief `sonde record [--no-restart] SCRIPT`: restarts the application (unless
///        --no-restart), records until Enter, and writes the script.
void recordCommand(const Options &options, const QStringList &args);

} // namespace Sonde::Cli
