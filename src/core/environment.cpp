/// @file environment.cpp
/// @brief Sonde's environment variables, with the old QTMCP_ names still read (design 0026).

#include "environment_p.h"

#include <QtCore/QByteArray>
#include <QtCore/QLoggingCategory>
#include <QtCore/QMutex>
#include <QtCore/QSet>

namespace Sonde::Environment {

namespace {

Q_LOGGING_CATEGORY(lcEnvironment, "sonde.environment")

/// @brief The prefix of Sonde's environment variables.
constexpr QByteArrayView kPrefix = "SONDE_";
/// @brief Their prefix before the rename to Sonde (design 0026).
constexpr QByteArrayView kOldPrefix = "QTMCP_";

/// @brief The old names read so far, and their notes, guarded by mutex().
struct OldNames
{
    QMutex mutex; ///< Guards the other members.
    QSet<QByteArray> seen; ///< Old names already warned about.
    QStringList notes; ///< One line for each.
};

/// @brief The process's record of old names read.
OldNames &oldNames()
{
    static OldNames names;
    return names;
}

/// @brief The old name of @p name: QTMCP_HTTP for SONDE_HTTP. Empty if it has none.
QByteArray oldName(const char *name)
{
    const QByteArrayView view(name);
    if (!view.startsWith(kPrefix))
        return { };
    return kOldPrefix.toByteArray() + view.sliced(kPrefix.size()).toByteArray();
}

/// @brief The name to read: @p name if it is set, else its old name if that is (noted and
///        warned about once), else empty.
QByteArray nameToRead(const char *name)
{
    if (qEnvironmentVariableIsSet(name))
        return name;
    QByteArray old = oldName(name);
    if (old.isEmpty() || !qEnvironmentVariableIsSet(old.constData()))
        return { };
    OldNames &names = oldNames();
    const QMutexLocker lock(&names.mutex);
    if (!names.seen.contains(old)) {
        names.seen.insert(old);
        const QString note =
                QStringLiteral("%1 is the old name of %2, read until Sonde 0.6: set %2 instead")
                        .arg(QLatin1StringView(old), QLatin1StringView(name));
        names.notes.append(note);
        qCWarning(lcEnvironment, "%s", qUtf8Printable(note));
    }
    return old;
}

} // namespace

QString string(const char *name)
{
    const QByteArray read = nameToRead(name);
    return read.isEmpty() ? QString() : qEnvironmentVariable(read.constData());
}

bool isSet(const char *name)
{
    return !nameToRead(name).isEmpty();
}

int intValue(const char *name)
{
    const QByteArray read = nameToRead(name);
    return read.isEmpty() ? 0 : qEnvironmentVariableIntValue(read.constData());
}

QStringList oldNamesInUse()
{
    OldNames &names = oldNames();
    const QMutexLocker lock(&names.mutex);
    return names.notes;
}

} // namespace Sonde::Environment
