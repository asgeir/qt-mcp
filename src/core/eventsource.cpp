/// @file eventsource.cpp
/// @brief Implementation of EventSource.

#include <qtmcp/eventsource.h>

#include <QtCore/QThread>
#include <utility>

namespace QtMcp {

EventSource::EventSource(QString name, QObject *parent) : QObject(parent), m_name(std::move(name))
{
    static const int id = qRegisterMetaType<QtMcp::Event>();
    Q_UNUSED(id);
}

EventSource::~EventSource() = default;

void EventSource::emitEvent(LogLevel level, const QString &message, const QString &category,
                            const QJsonObject &data)
{
    Event e;
    e.timestamp = QDateTime::currentDateTime();
    e.source = m_name;
    e.level = level;
    e.category = category;
    e.message = message;
    e.data = data;

    if (QThread::currentThread() == thread()) {
        Q_EMIT eventOccurred(e);
    } else {
        QMetaObject::invokeMethod(
                this, [this, e] { Q_EMIT eventOccurred(e); }, Qt::QueuedConnection);
    }
}

} // namespace QtMcp
