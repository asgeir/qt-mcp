#pragma once

/// @file overflowtools_p.h
/// @brief Private: installs layout_overflow (overflowtools.cpp), for installWindowTools().

#include <qtmcp/server.h>

namespace QtMcp {

/// @brief Registers layout_overflow.
void installLayoutOverflow(Server &server);

} // namespace QtMcp
