#pragma once

/// @file staterecord_p.h
/// @brief Private: the state_record tool (design 0042), installed by installStateTools().

namespace Sonde {

class Server;

/// @brief Registers state_record: watch property paths for a while, with hitches and jumps
///        flagged.
void installStateRecord(Server &server);

} // namespace Sonde
