/// @file main.cpp
/// @brief Qt Quick demo application with the Sonde debug server embedded.

// A small Qt Quick application with the Sonde debug server embedded.
// Configure listeners with SONDE_HTTP / SONDE_LOCAL, or it defaults to
// HTTP on 127.0.0.1:8766 and the local socket "sonde-quick-demo".

#include <sonde/guitools.h>
#include <sonde/qmltools.h>
#include <sonde/quickintegration.h>
#include <sonde/server.h>

#include <QtGui/QGuiApplication>
#include <QtQml/QQmlApplicationEngine>

/// @brief Starts the QML demo with MCP listeners from SONDE_* variables or defaults.
int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("sonde-quick-demo"));

    Sonde::Server mcp;
    Sonde::installQuickIntegration();
    Sonde::installStandardTools(mcp);
    Sonde::installQmlTools(mcp); // qml_eval, qml_binding, ui_open_qml, ui_close
    if (!mcp.listenFromEnvironment()) {
        mcp.listenHttp(QHostAddress::LocalHost, 8766);
        mcp.listenLocal(QStringLiteral("sonde-quick-demo"));
    }
    qInfo("MCP (HTTP): %s", qPrintable(mcp.httpUrl().toString()));

    QQmlApplicationEngine engine;
    QObject::connect(
            &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
            [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("SondeDemo", "Main");
    return QGuiApplication::exec();
}
