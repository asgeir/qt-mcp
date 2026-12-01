// An application that uses an installed Sonde (design 0025): built by tests/package_test.py.

#include <sonde/guitools.h>
#include <sonde/qmltools.h>
#include <sonde/server.h>
#include <sonde/widgetsintegration.h>

#include <QtWidgets/QApplication>
#include <QtWidgets/QLabel>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("package-consumer"));

    Sonde::Server mcp;
    Sonde::installWidgetsIntegration();
    Sonde::installStandardTools(mcp);
    Sonde::installQmlTools(mcp); // from Sonde::Quick
    if (!mcp.listenFromEnvironment())
        return 1;

    QLabel label(QStringLiteral("Installed Sonde"));
    label.setObjectName(QStringLiteral("greeting"));
    label.show();
    return QApplication::exec();
}
