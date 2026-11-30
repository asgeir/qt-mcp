#pragma once

/// @file qmldebugclient_p.h
/// @brief An in-process client of the QML engine debug service (design 0022, step 2a).

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QUrl>
#include <QtCore/QVariant>

#include <functional>

namespace QtMcp::QmlDebug {

/// @brief A property as the engine debug service reports it.
struct ServiceProperty
{
    QString name; ///< Property name.
    QString typeName; ///< Its type's name.
    QVariant value; ///< Its value, if the service could send it.
    bool bound = false; ///< Whether a QML binding sets it now.
};

/// @brief An object as the engine debug service reports it.
struct ServiceObject
{
    int debugId = -1; ///< The service's id for it.
    int parentId = -1; ///< The service's id for its parent.
    QString typeName; ///< Its QML type name.
    QString idString; ///< Its id in QML, if it has one.
    QString objectName; ///< Its objectName.
    QUrl url; ///< The file it is declared in.
    int line = -1; ///< Where in that file.
    int column = -1; ///< Where on that line.
    QList<ServiceProperty> properties; ///< Its properties (only from a full fetch).
};

/// @brief Turns on QML debugging, with only the engine debug service, connected to a
///        local socket QtMcp opened itself. Does nothing after the first call.
///
/// Must run before the first QQmlEngine is created: the service doesn't learn
/// about engines created earlier. It is off when QTMCP_QML_DEBUG is 0, when
/// the application was started with -qmljsdebugger (Qt Creator's QML
/// debugger, which takes the process's only debug connector), and when Qt was
/// built without QML debugging. status() says which.
void start();

/// @brief Whether the engine debug service is connected and answering.
bool isAvailable();

/// @brief What binding inspection through the service can do now, for app_info and
///        qml_binding: "available", or why not.
QString status();

/// @brief Called with the object (properties included), or nullptr and why not.
using FetchCallback = std::function<void(const ServiceObject *object, const QString &error)>;

/// @brief Asks the service for @p object and its properties, each with whether it is bound now.
///
/// Answers later, on the main thread, through @p done, unless @p context is
/// destroyed first. The service names objects by ids of its own; @p object is
/// matched to one by its objectName, QML id and parents, and by its position
/// among its parent's children when siblings look the same.
void fetchProperties(QObject *object, QObject *context, const FetchCallback &done);

} // namespace QtMcp::QmlDebug
