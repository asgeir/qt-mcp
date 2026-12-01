/// @file eventsource.cpp
/// @brief Implementation of EventSource.

#include <sonde/eventsource.h>

#include <utility>

namespace Sonde {

EventSource::EventSource(QString name, QObject *parent) : QObject(parent), m_name(std::move(name))
{
    static const int id = qRegisterMetaType<Sonde::Event>();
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
    // On the calling thread: a Server records the event right away, so events from
    // other threads arrive even while the source's thread is blocked. Receivers
    // that connect with a context object get it on their own thread, as usual.
    Q_EMIT eventOccurred(e);
}

} // namespace Sonde
