#pragma once

/// @file instance.h
/// @brief QtMcp::instanceKey(): a name for this build of the application (design 0018).

#include <qtmcp/qtmcp_core_export.h>

#include <QtCore/QString>

namespace QtMcp {

/// @brief This build's instance key: three words, such as `amber-falcon-tide`.
///
/// The key is the instanceKeyFor() of the application's executable, so each
/// checkout, which builds its own executable, gets its own key, and a copy
/// started from an IDE gets the same key as one started by `qtmcp-run`.
/// Server::listenFromEnvironment() puts it in place of `{instance}` in
/// `QTMCP_LOCAL` and `QTMCP_HTTP`. For development builds only: a release
/// build shouldn't read QtMcp settings from the environment at all.
QTMCP_CORE_EXPORT QString instanceKey();

/// @brief The instance key of the executable at @p path.
///
/// The first 33 bits of the SHA-1 of @p path, in UTF-8, most significant
/// first, as three 11-bit indexes into the BIP39 English word list, joined
/// by hyphens. `tools/qtmcp-run` computes the same. @p path is used as
/// given: instanceKey() passes the canonical path.
QTMCP_CORE_EXPORT QString instanceKeyFor(const QString &path);

} // namespace QtMcp
