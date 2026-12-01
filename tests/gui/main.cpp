// GoogleTest entry point for the GUI tests: a QApplication on the offscreen
// platform (unless QT_QPA_PLATFORM says otherwise).

#include <QtWidgets/QApplication>

#include "testsupport.h"

#include <gtest/gtest.h>

int main(int argc, char **argv)
{
    SondeTest::reportCrashesOnStderr();
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    const QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("sonde-gui-tests"));
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
