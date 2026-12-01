#pragma once

/// @file help.h
/// @brief What `sonde --help` prints.

#include <QtCore/QString>

namespace Sonde::Cli {

/// @brief The help `sonde --help` prints, without the newline print() adds.
QString usageText();

} // namespace Sonde::Cli
