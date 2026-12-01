/// @file signaltools.cpp
/// @brief The signal_watch / signal_unwatch tools: signal emissions as events.
///        Also the argument capture they share with signal_trace_start (signaltrace.cpp).

#include "server_p.h"
#include "signalcapture_p.h"

#include <sonde/eventsource.h>
#include <sonde/introspectiontools.h>
#include <sonde/objecttree.h>
#include <sonde/schema.h>

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QMap>
#include <QtCore/QMetaMethod>
#include <QtCore/QPointer>
#include <QtCore/QThread>

namespace Sonde {

using namespace ObjectTree;

namespace SignalCapture {

QVariantList arguments(const QMetaMethod &signal, void *const *argv)
{
    // destroyed(QObject*) passes the object whose destructor is running.
    const bool dying = signal.methodSignature() == QByteArrayView("destroyed(QObject*)");
    QVariantList args;
    for (int i = 0; i < signal.parameterCount(); ++i) {
        const QMetaType type = signal.parameterMetaType(i);
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): Qt's argv convention, i + 1 <= parameterCount
        const void *arg = argv[i + 1];
        if (!type.isValid()) {
            args << QStringLiteral("<%1>").arg(QString::fromLatin1(signal.parameterTypeName(i)));
        } else if (type.flags() & QMetaType::PointerToQObject) {
            QObject *object = *static_cast<QObject *const *>(arg);
            if (dying) {
                // A QPointer to an object being destroyed touches data its destructor has
                // already freed (found by the chaos test, design 0029): only its id.
                args << QVariant(object ? idFor(object) : QString());
            } else {
                // Kept as a guarded pointer: by the time it is described, the object may be gone.
                args << QVariant::fromValue(QPointer<QObject>(object));
            }
        } else {
            args << QVariant(type, arg);
        }
    }
    return args;
}

QJsonArray toJson(const QVariantList &args, QStringList *texts)
{
    QJsonArray values;
    for (const QVariant &arg : args) {
        QJsonValue v;
        if (arg.metaType() == QMetaType::fromType<QPointer<QObject>>()) {
            QObject *o = arg.value<QPointer<QObject>>().data();
            v = o ? variantToJson(QVariant::fromValue(o)) : QJsonValue::Null;
        } else {
            v = variantToJson(arg);
        }
        values.append(v);
        if (texts)
            *texts << jsonText(v);
    }
    return values;
}

bool &recording()
{
    thread_local bool flag = false;
    return flag;
}

} // namespace SignalCapture

namespace {

/// @brief Most watches that can be active at once.
constexpr int kMaxWatches = 64;

/// @brief Name of the event source the emissions go to.
constexpr QLatin1StringView kSourceName("signals");

/// @brief Turns each emission of one signal of one object into an event.
///
/// This is the technique QSignalSpy uses (QtTest can't be a dependency of
/// Core): the class has no Q_OBJECT, connects the signal to the first method
/// index after QObject's own, and handles calls to that index in
/// qt_metacall(), where @c argv holds pointers to the signal's arguments.
/// The connection is direct, so the arguments are read while they are valid.
/// Only objects in the server's thread are watched (see signal_watch), but a
/// worker thread can still emit such an object's signal: then the arguments
/// are copied there and the event is made on this object's thread.
class SignalWatcher : public QObject
{
public:
    /// @brief Connects @p signal of @p sender; emissions go to @p events as watch @p watch.
    SignalWatcher(int watch, QObject *sender, const QMetaMethod &signal, EventSource *events)
        : QObject(events),
          m_watch(watch),
          m_signal(signal),
          m_events(events),
          m_sender(describeBrief(sender)),
          m_senderId(idFor(sender))
    {
        m_connected = static_cast<bool>(QMetaObject::connect(
                sender, signal.methodIndex(), this, QObject::staticMetaObject.methodCount(),
                Qt::DirectConnection, nullptr));
    }
    Q_DISABLE_COPY_MOVE(SignalWatcher)
    ~SignalWatcher() override = default;

    /// @brief Whether the connection was made.
    bool isConnected() const { return m_connected; }
    /// @brief The watched signal's signature, e.g. "clicked(bool)".
    QString signature() const { return QString::fromLatin1(m_signal.methodSignature()); }
    /// @brief What is watched, e.g. "@0x.. QPushButton#ok clicked(bool)".
    QString what() const { return m_sender + QLatin1Char(' ') + signature(); }

    /// @brief Handles the slot this watcher was connected to; everything else goes to QObject.
    int qt_metacall(QMetaObject::Call call, int id, void **argv) override
    {
        id = QObject::qt_metacall(call, id, argv);
        if (id < 0)
            return id;
        if (call == QMetaObject::InvokeMetaMethod) {
            if (id == 0)
                record(argv);
            --id;
        }
        return id;
    }

private:
    /// @brief Emits one event for an emission whose arguments are argv[1..n].
    void record(void **argv)
    {
        // Watching the event machinery's own signals would otherwise recurse.
        const SignalCapture::Guard guard;
        if (!guard.active())
            return;
        const QVariantList args = SignalCapture::arguments(m_signal, argv);
        if (QThread::currentThread() == thread()) {
            emitRecorded(args);
        } else {
            // Emitted from another thread (the object lives here, but a worker emitted the signal):
            // describe it and emit the event on this thread, where the tree may be touched.
            QMetaObject::invokeMethod(
                    this, [this, args] { emitRecorded(args); }, Qt::QueuedConnection);
        }
    }

    /// @brief Emits the event for one emission whose arguments record() captured.
    void emitRecorded(const QVariantList &args)
    {
        const SignalCapture::Guard guard;
        QStringList texts;
        const QJsonArray values = SignalCapture::toJson(args, &texts);
        const QString name = QString::fromLatin1(m_signal.name());
        m_events->emitEvent(
                LogLevel::Info,
                QStringLiteral("%1 %2(%3)").arg(m_sender, name, texts.join(QStringLiteral(", "))),
                name,
                { { QStringLiteral("watch"), m_watch },
                  { QStringLiteral("object"), m_senderId },
                  { QStringLiteral("signal"), signature() },
                  { QStringLiteral("arguments"), values } });
    }

    int m_watch; ///< Watch id.
    QMetaMethod m_signal; ///< The watched signal.
    EventSource *m_events; ///< Where emissions go (this object's parent).
    QString m_sender; ///< describeBrief() of the sender, taken when the watch started.
    QString m_senderId; ///< idFor() of the sender.
    bool m_connected = false; ///< Whether QMetaObject::connect succeeded.
};

/// @brief The active watches: an id each, and one watcher per watched overload.
struct Watches
{
    QPointer<EventSource> events; ///< The "signals" source; owns the watchers.
    QMap<int, QList<SignalWatcher *>> active; ///< Watchers by watch id.
    int nextId = 1; ///< Id of the next watch.

    /// @brief Ends watch @p id. @return What it watched, or an empty string if there is no such watch.
    QString remove(int id)
    {
        const QList<SignalWatcher *> watchers = active.take(id);
        QStringList what;
        for (SignalWatcher *w : watchers) {
            what << w->what();
            w->deleteLater(); // also disconnects
        }
        return what.join(QStringLiteral(", "));
    }
};

/// @brief Whether @p m is a copy moc made for a default argument.
bool isClone(const QMetaMethod &m)
{
    return (static_cast<unsigned int>(m.attributes())
            & static_cast<unsigned int>(QMetaMethod::Cloned))
            != 0;
}

/// @brief The signals of @p mo named @p name, or with exactly that signature if @p name contains '('.
///
/// By name, moc's clones are left out: for a signal with default arguments,
/// such as QAbstractButton::clicked(bool checked = false), moc adds clicked(),
/// which is emitted together with clicked(bool). Watching both would report
/// every emission twice.
QList<QMetaMethod> matchingSignals(const QMetaObject *mo, const QString &name)
{
    const bool bySignature = name.contains(QLatin1Char('('));
    const QByteArray wanted = bySignature
            ? QMetaObject::normalizedSignature(name.toLatin1().constData())
            : name.toLatin1();
    QList<QMetaMethod> found;
    for (int i = 0; i < mo->methodCount(); ++i) {
        const QMetaMethod m = mo->method(i);
        if (m.methodType() != QMetaMethod::Signal)
            continue;
        if (bySignature ? m.methodSignature() == wanted : (m.name() == wanted && !isClone(m))) {
            found << m;
        }
    }
    return found;
}

/// @brief The signal names of @p mo, for error messages.
QString signalNames(const QMetaObject *mo)
{
    QStringList names;
    for (int i = 0; i < mo->methodCount(); ++i) {
        const QMetaMethod m = mo->method(i);
        if (m.methodType() == QMetaMethod::Signal && !names.contains(QString::fromLatin1(m.name())))
            names << QString::fromLatin1(m.name());
    }
    return names.join(QStringLiteral(", "));
}

/// @brief The signal_watch tool.
ToolResult signalWatch(Server &server, const std::shared_ptr<Watches> &watches,
                       const QJsonObject &args)
{
    if (!watches->events) {
        return ToolResult::error(
                QStringLiteral("The '%1' event source was removed").arg(kSourceName));
    }
    const auto found = find(args.value(QStringLiteral("object")).toString());
    if (!found)
        return ToolResult::error(found.error().message);
    QObject *o = *found;
    if (o->thread() != watches->events->thread()) {
        return ToolResult::error(QStringLiteral("%1 lives in another thread; only objects in the "
                                                "main thread can be watched")
                                         .arg(describe(o)));
    }
    const QString name = args.value(QStringLiteral("signal")).toString();
    const QList<QMetaMethod> matches = matchingSignals(o->metaObject(), name);
    if (matches.isEmpty()) {
        return ToolResult::error(QStringLiteral("%1 has no signal '%2'. Its signals: %3")
                                         .arg(describe(o), name, signalNames(o->metaObject())));
    }
    if (watches->active.size() >= kMaxWatches) {
        return ToolResult::error(
                QStringLiteral("Too many watches (limit %1); end some with signal_unwatch")
                        .arg(kMaxWatches));
    }

    const int id = watches->nextId++;
    QList<SignalWatcher *> watchers;
    QStringList signatures;
    for (const QMetaMethod &m : matches) {
        auto *w = new SignalWatcher(id, o, m, watches->events);
        if (!w->isConnected()) {
            delete w;
            continue;
        }
        watchers << w;
        signatures << w->signature();
    }
    if (watchers.isEmpty()) {
        return ToolResult::error(
                QStringLiteral("Could not connect to '%1' of %2").arg(name, describe(o)));
    }
    watches->active.insert(id, watchers);

    // The watch ends with the object. Only the first watcher's connection does
    // the work; the context object makes it go away with the watcher.
    QObject::connect(
            o, &QObject::destroyed, watchers.constFirst(),
            [weak = std::weak_ptr<Watches>(watches), id, what = describeBrief(o)] {
                const auto ws = weak.lock();
                if (!ws || !ws->active.contains(id))
                    return;
                ws->remove(id);
                if (ws->events) {
                    ws->events->emitEvent(
                            LogLevel::Info,
                            QStringLiteral("%1 was destroyed; watch %2 ended").arg(what).arg(id),
                            QStringLiteral("destroyed"), { { QStringLiteral("watch"), id } });
                }
            });

    const quint64 last = ServerPrivate::get(&server)->lastSequence();
    const QJsonObject result{ { QStringLiteral("watch"), id },
                              { QStringLiteral("object"), idFor(o) },
                              { QStringLiteral("signals"), QJsonArray::fromStringList(signatures) },
                              { QStringLiteral("lastSequence"), static_cast<qint64>(last) } };
    return ToolResult::text(QStringLiteral("Watch %1: %2 %3. Each emission becomes an event from "
                                           "source '%4'. After acting, call "
                                           "event_wait with sources=['%4'] and sinceSequence=%5 "
                                           "(or event_read) to see them.")
                                    .arg(id)
                                    .arg(describeBrief(o), signatures.join(QStringLiteral(", ")),
                                         kSourceName)
                                    .arg(last))
            .setStructuredContent(result);
}

/// @brief The signal_unwatch tool.
ToolResult signalUnwatch(const std::shared_ptr<Watches> &watches, const QJsonObject &args)
{
    if (args.value(QStringLiteral("all")).toBool()) {
        const QList<int> ids = watches->active.keys();
        for (const int id : ids)
            watches->remove(id);
        return ToolResult::text(QStringLiteral("Ended %1 watch(es)").arg(ids.size()));
    }
    if (!args.contains(QStringLiteral("watch"))) {
        return ToolResult::error(
                QStringLiteral("Give 'watch' (an id from signal_watch) or 'all': true"));
    }
    const double requested = args.value(QStringLiteral("watch")).toDouble();
    const int id = requested >= 1 && requested <= watches->nextId ? static_cast<int>(requested) : 0;
    const QString what = watches->remove(id);
    if (what.isEmpty()) {
        QStringList ids;
        for (const int active : watches->active.keys())
            ids << QString::number(active);
        return ToolResult::error(QStringLiteral("No watch %1. Active watches: %2")
                                         .arg(requested)
                                         .arg(ids.isEmpty() ? QStringLiteral("none")
                                                            : ids.join(QStringLiteral(", "))));
    }
    return ToolResult::text(QStringLiteral("Ended watch %1 (%2)").arg(id).arg(what));
}

} // namespace

void installSignalTools(Server &server)
{
    if (server.hasTool(QStringLiteral("signal_watch")))
        return; // already installed (installStandardTools may be called more than once)
    auto *events = new EventSource(
            QString(kSourceName), QStringLiteral("emissions of signals watched with signal_watch"));
    server.addEventSource(events);
    const auto watches = std::make_shared<Watches>();
    watches->events = events;

    ToolDefinition watch;
    watch.name = QStringLiteral("signal_watch");
    watch.title = QStringLiteral("Watch a signal");
    watch.description =
            QStringLiteral(
                    "Record each emission of one signal as an event (source 'signals'), with its "
                    "arguments, e.g. to check that a click emits clicked(). Returns a watch id and "
                    "lastSequence: act, then call event_wait with sources=['signals'] and that "
                    "sinceSequence. Lasts until signal_unwatch or until the object goes; at most "
                    "%1. To find out which signals fire, use signal_trace_start.")
                    .arg(kMaxWatches);
    watch.inputSchema = Schema::object(
            {
                    { QStringLiteral("object"),
                      Schema::property(JsonType::String, QStringLiteral("Object spec.")) },
                    { QStringLiteral("signal"),
                      Schema::property(JsonType::String,
                                       QStringLiteral("Signal name (every overload) or signature, "
                                                      "e.g. 'valueChanged(int)'.")) },
            },
            { QStringLiteral("object"), QStringLiteral("signal") });
    server.addTool(watch, [&server, watches](const QJsonObject &args) {
        return signalWatch(server, watches, args);
    });

    ToolDefinition unwatch;
    unwatch.name = QStringLiteral("signal_unwatch");
    unwatch.title = QStringLiteral("Stop watching a signal");
    unwatch.description = QStringLiteral("End a watch started with signal_watch, or all of them.");
    unwatch.inputSchema = Schema::object({
            { QStringLiteral("watch"),
              Schema::property(JsonType::Integer, QStringLiteral("Watch id from signal_watch.")) },
            { QStringLiteral("all"),
              Schema::property(JsonType::Boolean,
                               QStringLiteral("End every watch (default false).")) },
    });
    server.addTool(unwatch,
                   [watches](const QJsonObject &args) { return signalUnwatch(watches, args); });

    installSignalTraceTools(server, events);
}

} // namespace Sonde
