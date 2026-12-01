#pragma once

/// @file peer_p.h
/// @brief Private: which process is at the other end of a local connection, and what it
///        is (design 0033). Best effort: what can't be learnt is -1 or empty.

#include <sonde/sonde_core_export.h>

#include <QtCore/QString>

namespace Sonde::Peer {

/// @brief The process id at the other end of the connected local socket or named pipe
///        @p descriptor (QLocalSocket::socketDescriptor()), or -1 if the system won't say.
SONDE_CORE_EXPORT qint64 localSocketPeer(qintptr descriptor);

/// @brief The program process @p pid runs, as a full path, or empty.
SONDE_CORE_EXPORT QString executableOf(qint64 pid);

/// @brief The parent of process @p pid, or -1.
SONDE_CORE_EXPORT qint64 parentOf(qint64 pid);

} // namespace Sonde::Peer
