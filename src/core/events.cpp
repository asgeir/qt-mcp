/// @file events.cpp
/// @brief Event buffer, the events_read / events_wait tools and events:// resources.

// Event buffer, event tools and event resources.

#include "server_p.h"

#include <qtmcp/schema.h>

#include <QtCore/QJsonDocument>

namespace QtMcp {

/// @brief Default number of events returned by events_read.
static constexpr int kDefaultReadLimit = 100;
/// @brief Upper bound for the limit argument.
static constexpr int kMaxReadLimit = 2000;
/// @brief Default events_wait timeout.
static constexpr int kDefaultWaitMs = 10000;
/// @brief Upper bound for the events_wait timeout.
static constexpr int kMaxWaitMs = 300000;

/// @brief The events:// resource URI of a source.
static QString resourceUriFor(const QString &sourceName)
{
    return QStringLiteral("events://") + sourceName;
}

bool EventFilter::matches(const Event &e) const
{
    if (e.sequence <= since)
        return false;
    if (e.level < minLevel)
        return false;
    if (!sources.isEmpty() && !sources.contains(e.source))
        return false;
    if (!contains.isEmpty() && !e.message.contains(contains, Qt::CaseInsensitive)
        && !e.category.contains(contains, Qt::CaseInsensitive))
        return false;
    if (!regex.pattern().isEmpty() && !regex.match(e.message).hasMatch()
        && !regex.match(e.category).hasMatch())
        return false;
    return true;
}

std::optional<EventFilter> EventFilter::fromArguments(const QJsonObject &args, QString *error)
{
    EventFilter f;
    for (const auto &s : args.value(QStringLiteral("sources")).toArray())
        f.sources << s.toString();
    if (args.contains(QStringLiteral("minLevel"))) {
        const auto level = logLevelFromName(args.value(QStringLiteral("minLevel")).toString());
        if (!level) {
            *error = QStringLiteral("Unknown minLevel; use one of: ")
                    + logLevelNames().join(QStringLiteral(", "));
            return std::nullopt;
        }
        f.minLevel = *level;
    }
    f.contains = args.value(QStringLiteral("contains")).toString();
    const QString pattern = args.value(QStringLiteral("regex")).toString();
    if (!pattern.isEmpty()) {
        f.regex = QRegularExpression(pattern);
        if (!f.regex.isValid()) {
            *error = QStringLiteral("Invalid regex: ") + f.regex.errorString();
            return std::nullopt;
        }
    }
    // Clamp before converting: a double outside quint64's range would make the cast undefined.
    // 2^63 is far beyond any real sequence number and exactly representable as a double.
    constexpr double kMaxSince = 9223372036854775808.0;
    const double since = args.value(QStringLiteral("sinceSequence")).toDouble(0);
    f.since = since > 0 ? static_cast<quint64>(qMin(since, kMaxSince)) : 0;
    return f;
}

// --- EventBuffer -------------------------------------------------------------

namespace {

/// @brief Set while this thread is inside EventBuffer::record(): an event emitted
///        from there (a warning from Qt, say) would deadlock on the buffer's mutex.
bool &inRecord()
{
    thread_local bool flag = false;
    return flag;
}

} // namespace

QList<Event> EventBuffer::queryLocked(const EventFilter &filter, int limit, bool newest) const
{
    QList<Event> out;
    if (newest) {
        for (auto it = m_events.crbegin(); it != m_events.crend() && out.size() < limit; ++it) {
            if (filter.matches(*it))
                out.prepend(*it);
        }
    } else {
        for (auto it = m_events.cbegin(); it != m_events.cend() && out.size() < limit; ++it) {
            if (filter.matches(*it))
                out.append(*it);
        }
    }
    return out;
}

QList<Event> EventBuffer::query(const EventFilter &filter, int limit, bool newest) const
{
    const std::scoped_lock lock(m_mutex);
    return queryLocked(filter, limit, newest);
}

void EventBuffer::trimLocked()
{
    while (m_events.size() > static_cast<size_t>(m_capacity)) {
        m_events.pop_front();
        ++m_dropped;
    }
    // Notifications not sent yet are bounded the same way, should the
    // sessions' thread fall behind.
    while (m_pending.events.size() > m_capacity)
        m_pending.events.removeFirst();
}

void EventBuffer::record(const Event &incoming)
{
    if (inRecord())
        return; // emitted from inside record() itself; see inRecord()
    inRecord() = true;
    std::shared_ptr<HomeLink> link;
    std::function<void()> flush;
    {
        const std::scoped_lock lock(m_mutex);
        Event e = incoming;
        e.sequence = m_nextSequence++;
        m_events.push_back(e);
        m_pending.events.append(e);
        trimLocked();
        for (auto it = m_waiters.begin(); it != m_waiters.end();) {
            if ((*it)->filter.matches(e)) {
                m_pending.matches.append(
                        { (*it)->call, queryLocked((*it)->filter, (*it)->limit, false) });
                it = m_waiters.erase(it);
            } else {
                ++it;
            }
        }
        if (!m_flushPosted && m_flushLink) {
            m_flushPosted = true;
            link = m_flushLink;
            flush = m_flush;
        }
    }
    // Posted, never run inline: this may be deep inside a transport.
    if (link)
        link->post(std::move(flush));
    inRecord() = false;
}

QList<Event> EventBuffer::queryOrWait(const std::shared_ptr<Waiter> &waiter)
{
    const std::scoped_lock lock(m_mutex);
    QList<Event> existing = queryLocked(waiter->filter, waiter->limit, false);
    if (existing.isEmpty())
        m_waiters.append(waiter);
    return existing;
}

bool EventBuffer::removeWaiter(const std::shared_ptr<Waiter> &waiter)
{
    const std::scoped_lock lock(m_mutex);
    return m_waiters.removeOne(waiter);
}

EventBuffer::Pending EventBuffer::takePending()
{
    const std::scoped_lock lock(m_mutex);
    m_flushPosted = false;
    return std::exchange(m_pending, { });
}

void EventBuffer::setFlush(std::shared_ptr<HomeLink> link, std::function<void()> flush)
{
    const std::scoped_lock lock(m_mutex);
    m_flushLink = std::move(link);
    m_flush = std::move(flush);
    m_flushPosted = false; // a flush posted to the old link may never run
}

quint64 EventBuffer::lastSequence() const
{
    const std::scoped_lock lock(m_mutex);
    return m_nextSequence - 1;
}

quint64 EventBuffer::firstSequence() const
{
    const std::scoped_lock lock(m_mutex);
    return m_events.empty() ? 0 : m_events.front().sequence;
}

int EventBuffer::capacity() const
{
    const std::scoped_lock lock(m_mutex);
    return m_capacity;
}

void EventBuffer::setCapacity(int capacity)
{
    const std::scoped_lock lock(m_mutex);
    m_capacity = qMax(1, capacity);
    trimLocked();
}

// --- ServerPrivate ---------------------------------------------------------------

QString ServerPrivate::formatEvents(const QList<Event> &list)
{
    QStringList lines;
    lines.reserve(list.size());
    for (const Event &e : list)
        lines << e.toLine();
    return lines.join(QLatin1Char('\n'));
}

void ServerPrivate::flushEvents()
{
    // Through ioLink: a flush posted before the worker started runs on this
    // thread, but the sessions may be the worker's by now (design 0015, phase 3).
    ioLink->run([this] {
        const EventBuffer::Pending pending = eventBuffer->takePending();
        for (const Event &e : pending.events) {
            q->sendLogMessage(e.level, e.source, e.toJson());
            dirtyEventResources.insert(resourceUriFor(e.source));
        }
        for (const EventBuffer::Match &m : pending.matches) {
            m.call.finish(
                    ToolResult::text(formatEvents(m.events))
                            .setStructuredContent(QJsonObject{
                                    { QStringLiteral("matched"), true },
                                    { QStringLiteral("lastSequence"),
                                      static_cast<qint64>(m.events.constLast().sequence) } }));
        }
        if (dirtyEventResources.isEmpty() || eventResourcesScheduled)
            return;
        // Resource updates are throttled to one per resource every 250 ms.
        eventResourcesScheduled = true;
        QTimer::singleShot(250, ioObject(), [this] {
            ioLink->run([this] {
                eventResourcesScheduled = false;
                const auto uris = std::exchange(dirtyEventResources, { });
                for (const QString &uri : uris)
                    q->notifyResourceUpdated(uri);
            });
        });
    });
}

namespace {

/// @brief The filter arguments shared by events_read and events_wait (sources limited to @p sourceNames).
QJsonObject filterProperties(const QStringList &sourceNames)
{
    return QJsonObject{
        { QStringLiteral("sources"),
          Schema::arrayProperty(Schema::enumProperty(sourceNames, QStringLiteral("A source name.")),
                                QStringLiteral("Only these event sources (default: all).")) },
        { QStringLiteral("minLevel"),
          Schema::enumProperty(logLevelNames(),
                               QStringLiteral("Minimum severity (default: debug).")) },
        { QStringLiteral("contains"),
          Schema::property("string",
                           QStringLiteral("Case-insensitive substring of message or category.")) },
        { QStringLiteral("regex"),
          Schema::property(
                  "string",
                  QStringLiteral("Regular expression matched against message or category.")) },
        { QStringLiteral("limit"),
          Schema::property("integer",
                           QStringLiteral("Maximum events to return (default %1, max %2).")
                                   .arg(kDefaultReadLimit)
                                   .arg(kMaxReadLimit)) },
    };
}

/// @brief The limit argument, bounded to 1..kMaxReadLimit.
int limitArgument(const QJsonObject &args)
{
    return qBound(1, args.value(QStringLiteral("limit")).toInt(kDefaultReadLimit), kMaxReadLimit);
}

/// @brief The events_wait result for @p matched events (empty: timed out after @p timeoutMs).
ToolResult waitResult(const QList<Event> &matched, quint64 lastSequence, int timeoutMs)
{
    if (matched.isEmpty()) {
        return ToolResult::text(
                       QStringLiteral("Timed out after %1 ms; no matching events. lastSequence=%2")
                               .arg(timeoutMs)
                               .arg(lastSequence))
                .setStructuredContent(QJsonObject{
                        { QStringLiteral("matched"), false },
                        { QStringLiteral("lastSequence"), static_cast<qint64>(lastSequence) } });
    }
    return ToolResult::text(ServerPrivate::formatEvents(matched))
            .setStructuredContent(
                    QJsonObject{ { QStringLiteral("matched"), true },
                                 { QStringLiteral("lastSequence"),
                                   static_cast<qint64>(matched.constLast().sequence) } });
}

} // namespace

ToolResult ServerPrivate::eventsRead(const QJsonObject &args) const
{
    QString error;
    const auto filter = EventFilter::fromArguments(args, &error);
    if (!filter)
        return ToolResult::error(error);
    const int limit = limitArgument(args);
    const bool tail = args.contains(QStringLiteral("sinceSequence"));

    // Ask for one more than the limit to learn whether there are more.
    QList<Event> shown = queryEvents(*filter, limit + 1, !tail);
    const bool more = shown.size() > limit;
    if (more && tail) {
        shown.removeLast();
    } else if (more) {
        shown.removeFirst();
    }

    quint64 last = shown.isEmpty() ? lastSequence() : shown.constLast().sequence;
    if (shown.isEmpty() && tail)
        last = filter->since;

    QString text = QStringLiteral("%1 event(s); lastSequence=%2; buffer holds #%3..#%4")
                           .arg(shown.size())
                           .arg(last)
                           .arg(eventBuffer->firstSequence())
                           .arg(lastSequence());
    if (more && tail) {
        text += QStringLiteral("; more available (call again with sinceSequence=%1)").arg(last);
    } else if (more) {
        text += QStringLiteral("; older matches omitted (raise limit or use sinceSequence)");
    }
    if (!shown.isEmpty())
        text += QLatin1Char('\n') + formatEvents(shown);
    return ToolResult::text(text).setStructuredContent(
            QJsonObject{ { QStringLiteral("count"), shown.size() },
                         { QStringLiteral("lastSequence"), static_cast<qint64>(last) },
                         { QStringLiteral("more"), more } });
}

void ServerPrivate::eventsWait(const ToolCall &call) const
{
    const QJsonObject args = call.arguments();
    QString error;
    auto filter = EventFilter::fromArguments(args, &error);
    if (!filter) {
        call.fail(error);
        return;
    }
    if (!args.contains(QStringLiteral("sinceSequence")))
        filter->since = lastSequence();
    const int limit = limitArgument(args);
    const int timeout =
            qBound(0, args.value(QStringLiteral("timeoutMs")).toInt(kDefaultWaitMs), kMaxWaitMs);

    const auto waiter = std::make_shared<EventBuffer::Waiter>();
    waiter->filter = *filter;
    waiter->call = call;
    waiter->limit = limit;
    if (const QList<Event> existing = eventBuffer->queryOrWait(waiter); !existing.isEmpty()) {
        call.finish(waitResult(existing, lastSequence(), timeout));
        return;
    }

    // Runs on the sessions' thread in WorkerThread mode, so this may be any thread:
    // whoever removes the waiter answers it. The timer is parented to the call's
    // context, so it goes away when the call ends.
    const std::weak_ptr<EventBuffer::Waiter> weak = waiter;
    QTimer::singleShot(timeout, call.context(), [buffer = eventBuffer, weak, timeout] {
        if (const auto w = weak.lock(); w && buffer->removeWaiter(w))
            w->call.finish(waitResult({ }, buffer->lastSequence(), timeout));
    });
    call.onCancelled([buffer = eventBuffer, weak] {
        if (const auto w = weak.lock())
            buffer->removeWaiter(w);
    });
}

void ServerPrivate::registerEventTools()
{
    QStringList names;
    QStringList described;
    for (const auto &s : std::as_const(sources)) {
        if (!s)
            continue;
        names << s->name();
        described << (s->description().isEmpty()
                              ? s->name()
                              : QStringLiteral("%1 (%2)").arg(s->name(), s->description()));
    }
    const QString sourceList = described.join(QStringLiteral("; "));
    const QJsonObject filterProps = filterProperties(names);

    QJsonObject readProps = filterProps;
    readProps.insert(
            QStringLiteral("sinceSequence"),
            Schema::property(
                    "integer",
                    QStringLiteral(
                            "Only events with a sequence number greater than this, oldest first. "
                            "Pass the lastSequence of a previous call to tail. Without it the "
                            "newest events are returned.")));
    ToolDefinition read;
    read.name = QStringLiteral("events_read");
    read.title = QStringLiteral("Read events");
    read.description =
            QStringLiteral("Read buffered application events (newest last). Each line is "
                           "'#sequence time level source[category]: message'. Sources: %1.")
                    .arg(sourceList);
    read.inputSchema = Schema::object(readProps);
    read.annotations = QJsonObject{ { QStringLiteral("readOnlyHint"), true } };
    // Both read only the buffer, so they answer while the server's thread is blocked.
    addThreadSafeTool(read,
                      [this](const ToolCall &call) { call.finish(eventsRead(call.arguments())); });

    QJsonObject waitProps = filterProps;
    waitProps.insert(
            QStringLiteral("sinceSequence"),
            Schema::property(
                    "integer",
                    QStringLiteral("Consider events after this sequence number. Defaults to the "
                                   "current last "
                                   "sequence, i.e. only events that happen after the call.")));
    waitProps.insert(QStringLiteral("timeoutMs"),
                     Schema::property("integer",
                                      QStringLiteral("How long to wait (default %1, max %2).")
                                              .arg(kDefaultWaitMs)
                                              .arg(kMaxWaitMs)));
    ToolDefinition wait;
    wait.name = QStringLiteral("events_wait");
    wait.title = QStringLiteral("Wait for an event");
    wait.description = QStringLiteral("Wait until an event matching the filter occurs, then return "
                                      "the matching events. "
                                      "Useful after injecting input: note lastSequence from "
                                      "events_read, act, then wait "
                                      "with that sinceSequence. Sources: %1.")
                               .arg(sourceList);
    wait.inputSchema = Schema::object(waitProps);
    wait.annotations = QJsonObject{ { QStringLiteral("readOnlyHint"), true } };
    addThreadSafeTool(wait, [this](const ToolCall &call) { eventsWait(call); });
}

// ---------------------------------------------------------------------------

void Server::addEventSource(EventSource *source)
{
    Q_ASSERT(source);
    if (d->sources.contains(source))
        return;
    if (!source->parent())
        source->setParent(this);
    d->sources.append(source);

    // Direct: recorded on the emitting thread, so events from other threads reach
    // the buffer while this one is blocked. The lambda holds only the buffer, which
    // stays valid however long an emission on another thread takes.
    connect(
            source, &EventSource::eventOccurred, this,
            [buffer = d->eventBuffer](const QtMcp::Event &e) { buffer->record(e); },
            Qt::DirectConnection);
    const QString name = source->name();
    connect(source, &QObject::destroyed, this, [this, name] {
        d->sources.removeAll(nullptr);
        removeResource(resourceUriFor(name));
        d->registerEventTools();
    });

    ResourceDefinition res;
    res.uri = resourceUriFor(name);
    res.name = name;
    res.title = QStringLiteral("%1 events").arg(name);
    res.description = source->description().isEmpty()
            ? QStringLiteral("Most recent events from '%1'").arg(name)
            : QStringLiteral("Most recent events: %1").arg(source->description());
    res.mimeType = QStringLiteral("text/plain");
    d->addThreadSafeResource(res, [buffer = d->eventBuffer, name](const QString &) {
        EventFilter f;
        f.sources << name;
        return ResourceContents::fromText(ServerPrivate::formatEvents(buffer->query(f, 500, true)));
    });

    d->registerEventTools();
}

QList<EventSource *> Server::eventSources() const
{
    QList<EventSource *> list;
    for (const auto &s : d->sources) {
        if (s)
            list << s.data();
    }
    return list;
}

void Server::setEventBufferCapacity(int capacity)
{
    d->eventBuffer->setCapacity(capacity);
}

int Server::eventBufferCapacity() const
{
    return d->eventBuffer->capacity();
}

} // namespace QtMcp
