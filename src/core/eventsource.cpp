/// @file eventsource.cpp
/// @brief Implementation of EventSource.

#include <sonde/eventsource.h>

#include <utility>

namespace Sonde {

/// @brief EventSource's private part.
class EventSourcePrivate
{
public:
    QString name; ///< Source name; fixed, so emitEvent() may read it from any thread.
    QString description; ///< Description for tools; fixed.
};

EventSource::EventSource(QString name, QString description, QObject *parent)
    : QObject(parent), d(new EventSourcePrivate{ std::move(name), std::move(description) })
{
    static const int id = qRegisterMetaType<Sonde::Event>();
    Q_UNUSED(id);
}

EventSource::~EventSource() = default;

QString EventSource::name() const
{
    return d->name;
}

QString EventSource::description() const
{
    return d->description;
}

void EventSource::emitEvent(LogLevel level, const QString &message, const QString &category,
                            const QJsonObject &data)
{
    Event e;
    e.timestamp = QDateTime::currentDateTime();
    e.source = d->name;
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
