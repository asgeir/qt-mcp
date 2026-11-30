/// @file main.cpp
/// @brief Qt Quick demo application with the QtMcp debug server embedded.

// A small Qt Quick application with the QtMcp debug server embedded.
// Configure listeners with QTMCP_HTTP / QTMCP_LOCAL, or it defaults to
// HTTP on 127.0.0.1:8766 and the local socket "qtmcp-quick-demo".

#include <qtmcp/guitools.h>
#include <qtmcp/qmltools.h>
#include <qtmcp/quickintegration.h>
#include <qtmcp/server.h>

#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>

/// @brief Starts the QML demo with MCP listeners from QTMCP_* variables or defaults.
int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("qtmcp-quick-demo"));

    QtMcp::Server mcp;
    QtMcp::installQuickIntegration();
    QtMcp::installStandardTools(mcp);
    QtMcp::installQmlTools(mcp); // qml_eval, qml_binding, ui_open_qml, ui_close
    if (!mcp.listenFromEnvironment()) {
        mcp.listenHttp(QHostAddress::LocalHost, 8766);
        mcp.listenLocal(QStringLiteral("qtmcp-quick-demo"));
    }
    qInfo("MCP (HTTP): %s", qPrintable(mcp.httpUrl().toString()));

    QQmlApplicationEngine engine;
    QObject::connect(
            &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
            [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("QtMcpDemo", "Main");
    return QGuiApplication::exec();
}
