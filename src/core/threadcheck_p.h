#pragma once

/// @file threadcheck_p.h
/// @brief Private: the loud checks that Sonde's thread-affine functions are called on the
///        right thread (design 0031, R9).

#include <sonde/sonde_core_export.h>

#include <QtCore/qglobal.h>

QT_BEGIN_NAMESPACE
class QObject;
QT_END_NAMESPACE

namespace Sonde::Detail {

/// @brief Whether this is the GUI thread (the application object's). If it isn't, says so
///        with qCritical(), naming @p function, and asserts: the caller races with the GUI.
///        True if there is no application object yet.
SONDE_CORE_EXPORT bool checkGuiThread(const char *function);

/// @brief Whether this is @p owner's thread. If it isn't, says so with qCritical(), naming
///        @p function, and asserts.
SONDE_CORE_EXPORT bool checkObjectThread(const QObject *owner, const char *function);

} // namespace Sonde::Detail

/// @brief Checks that this is @p owner's thread (see Sonde::Detail::checkObjectThread()).
#define SONDE_CHECK_THREAD(owner) ::Sonde::Detail::checkObjectThread(owner, Q_FUNC_INFO)
/// @brief Checks that this is the GUI thread (see Sonde::Detail::checkGuiThread()).
#define SONDE_CHECK_GUI_THREAD() ::Sonde::Detail::checkGuiThread(Q_FUNC_INFO)
