/// @file threadcheck.cpp
/// @brief The thread checks of threadcheck_p.h.

#include "threadcheck_p.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QThread>

namespace Sonde::Detail {

bool checkGuiThread(const char *function)
{
    const QCoreApplication *app = QCoreApplication::instance();
    if (!app || QThread::currentThread() == app->thread())
        return true;
    qCritical("Sonde: %s was called on a thread other than the GUI thread. The object tree and "
              "the windows belong to the GUI thread: call it there (QMetaObject::invokeMethod() "
              "with the application object as context gets you there).",
              function);
    Q_ASSERT_X(false, function, "called off the GUI thread");
    return false;
}

bool checkObjectThread(const QObject *owner, const char *function)
{
    if (!owner || QThread::currentThread() == owner->thread())
        return true;
    qCritical("Sonde: %s was called on a thread other than the one the %s lives in. It isn't "
              "thread-safe: call it on that thread.",
              function, owner->metaObject()->className());
    Q_ASSERT_X(false, function, "called off the object's thread");
    return false;
}

} // namespace Sonde::Detail
