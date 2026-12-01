#pragma once

/// @file overflowtools_p.h
/// @brief Private: installs layout_overflow (overflowtools.cpp), for installWindowTools().

#include <sonde/server.h>

namespace Sonde {

/// @brief Registers layout_overflow.
void installLayoutOverflow(Server &server);

} // namespace Sonde
