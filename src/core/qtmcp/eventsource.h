#pragma once

/// @file eventsource.h
/// @brief QtMcp::EventSource, the base class of event streams.

#include <qtmcp/types.h>

#include <QtCore/QObject>

namespace QtMcp {

/// @brief Base class for anything that produces a stream of events for MCP clients.
///
/// Events emitted by sources added to a Server are kept in a ring buffer and
/// made available through:
///   - MCP log notifications (notifications/message, filtered by logging/setLevel)
///   - the events_read / events_wait tools
///   - a subscribable resource, `events://<name>`
///
/// Use it directly or subclass it:
/// @code
/// auto *net = new QtMcp::EventSource("network");
/// server.addEventSource(net);
/// net->emitEvent(QtMcp::LogLevel::Warning, "Request timed out", "api");
/// @endcode
class QTMCP_CORE_EXPORT EventSource : public QObject
{
    Q_OBJECT
public:
    /// @brief Creates a source called @p name (used in filters and resource URIs).
    explicit EventSource(QString name, QObject *parent = nullptr);
    /// @brief Destroys the source; the server forgets it.
    ~EventSource() override;

    /// @brief The source's name.
    QString name() const { return m_name; }

    /// @brief Human-readable description shown in tool descriptions.
    QString description() const { return m_description; }
    /// @brief Sets the description. Set it before adding the source to a server.
    void setDescription(const QString &description) { m_description = description; }

    /// @brief Emits an event. Thread-safe: from other threads the event is
    ///        queued to the source's thread.
    void emitEvent(LogLevel level, const QString &message,
                   const QString &category = {}, const QJsonObject &data = {});

Q_SIGNALS:
    /// @brief An event was emitted (sequence is still 0; the server assigns it).
    void eventOccurred(const QtMcp::Event &event);

private:
    QString m_name;         ///< Source name.
    QString m_description;  ///< Description for tools.
};

} // namespace QtMcp
