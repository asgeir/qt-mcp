// GoogleTest entry point for the core tests: a QCoreApplication must exist
// for sockets, timers and the event loop.

#include <QtCore/QCoreApplication>

#include "testsupport.h"

#include <gtest/gtest.h>

int main(int argc, char **argv)
{
    SondeTest::reportCrashesOnStderr();
    const QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("sonde-core-tests"));
    QCoreApplication::setApplicationVersion(QStringLiteral("9.9"));
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
