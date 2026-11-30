#pragma once

/// @file instance_p.h
/// @brief Private: the `{instance}` placeholder in QTMCP_LOCAL and QTMCP_HTTP (design 0018).

#include <QtCore/QString>

#include <optional>

namespace QtMcp::Instance {

/// @brief The first port of the default `{instance}` range.
constexpr quint16 kDefaultPortLow = 8765;
/// @brief The last port of the default `{instance}` range.
constexpr quint16 kDefaultPortHigh = 9764;

/// @brief The 33-bit number behind the instance key of @p path.
quint64 keyBits(const QString &path);

/// @brief @p value with `{instance}` replaced by the instance key.
QString expandLocal(const QString &value);

/// @brief @p value with `{instance}` or `{instance:<low>-<high>}` replaced by a port.
/// @return The expanded value, or std::nullopt with @p error set if the range is invalid.
std::optional<QString> expandHttp(const QString &value, QString *error);

} // namespace QtMcp::Instance
