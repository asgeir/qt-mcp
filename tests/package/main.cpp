// An application that uses an installed QtMcp (design 0025): built by tests/package_test.py.

#include <qtmcp/guitools.h>
#include <qtmcp/qmltools.h>
#include <qtmcp/server.h>
#include <qtmcp/widgetsintegration.h>

#include <QtWidgets/QApplication>
#include <QtWidgets/QLabel>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("package-consumer"));

    QtMcp::Server mcp;
    QtMcp::installWidgetsIntegration();
    QtMcp::installStandardTools(mcp);
    QtMcp::installQmlTools(mcp); // from QtMcp::Quick
    if (!mcp.listenFromEnvironment())
        return 1;

    QLabel label(QStringLiteral("Installed QtMcp"));
    label.setObjectName(QStringLiteral("greeting"));
    label.show();
    return QApplication::exec();
}
