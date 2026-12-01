/// @file server.cpp
/// @brief Server, ServerPrivate dispatch, JSON-RPC helpers and ToolCall.

#include "environment_p.h"
#include "instance_p.h"
#include "server_p.h"
#include "toolrenames_p.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QJsonDocument>
#include <QtCore/QUuid>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace Sonde {

/// @brief Interval of the heartbeat on the server's thread (WorkerThread mode).
constexpr qint64 kHeartbeatMs = 100;
/// @brief app_status calls the main thread responding while its heartbeat is at most this late
///        (the default threshold of the stalls source too).
constexpr qint64 kRespondingMs = 250;
/// @brief How many recent stall events app_status shows.
constexpr int kRecentStalls = 3;

/// @brief Protocol versions this server speaks, newest first.
static const QStringList &supportedProtocolVersions()
{
    // Newest first. The Streamable HTTP transport requires 2025-03-26+, but
    // older clients can still talk to us over the local socket.
    static const QStringList versions{
        QStringLiteral("2025-11-25"),
        QStringLiteral("2025-06-18"),
        QStringLiteral("2025-03-26"),
        QStringLiteral("2024-11-05"),
    };
    return versions;
}

// ---------------------------------------------------------------------------
// JSON-RPC helpers
// ---------------------------------------------------------------------------

namespace JsonRpc {

QJsonObject result(const QJsonValue &id, const QJsonValue &result)
{
    return QJsonObject{ { QStringLiteral("jsonrpc"), QStringLiteral("2.0") },
                        { QStringLiteral("id"), id },
                        { QStringLiteral("result"), result } };
}

QJsonObject error(const QJsonValue &id, int code, const QString &message, const QJsonValue &data)
{
    QJsonObject err{ { QStringLiteral("code"), code }, { QStringLiteral("message"), message } };
    if (!data.isUndefined() && !data.isNull())
        err.insert(QStringLiteral("data"), data);
    return QJsonObject{ { QStringLiteral("jsonrpc"), QStringLiteral("2.0") },
                        { QStringLiteral("id"),
                          id.isUndefined() ? QJsonValue(QJsonValue::Null) : id },
                        { QStringLiteral("error"), err } };
}

QJsonObject notification(const QString &method, const QJsonObject &params)
{
    QJsonObject o{ { QStringLiteral("jsonrpc"), QStringLiteral("2.0") },
                   { QStringLiteral("method"), method } };
    if (!params.isEmpty())
        o.insert(QStringLiteral("params"), params);
    return o;
}

bool isRequest(const QJsonObject &message)
{
    return message.contains(QStringLiteral("method")) && message.contains(QStringLiteral("id"));
}

bool expectsResponse(const QJsonObject &message)
{
    return message.contains(QStringLiteral("id")) && !message.contains(QStringLiteral("result"))
            && !message.contains(QStringLiteral("error"));
}

} // namespace JsonRpc

/// @brief A JSON-RPC id serialized for use as a hash key.
static QString requestKey(const QJsonValue &id)
{
    return QString::fromUtf8(QJsonDocument(QJsonArray{ id }).toJson(QJsonDocument::Compact));
}

/// @brief Whether @p d is a whole number. Checked without converting to an integer
///        type, which would be undefined behaviour for values out of its range.
static bool isWholeNumber(double d)
{
    return std::isfinite(d) && std::trunc(d) == d;
}

/// @brief Whether @p v is a JSON value of JSON Schema type @p type.
static bool hasSchemaType(const QJsonValue &v, const QString &type)
{
    if (type == QLatin1StringView("string"))
        return v.isString();
    if (type == QLatin1StringView("number"))
        return v.isDouble();
    if (type == QLatin1StringView("integer"))
        return v.isDouble() && isWholeNumber(v.toDouble());
    if (type == QLatin1StringView("boolean"))
        return v.isBool();
    if (type == QLatin1StringView("array"))
        return v.isArray();
    if (type == QLatin1StringView("object"))
        return v.isObject();
    return false;
}

/// @brief The first argument the schema doesn't list, as an error message, or an empty string.
///
/// Unlike JSON Schema, an argument the schema's "properties" doesn't list is an error
/// unless "additionalProperties" allows it (true or a schema): a misspelt argument would
/// otherwise be dropped without a word. A schema with no "properties" accepts anything.
static QString unknownArgument(const QJsonObject &schema, const QJsonObject &args)
{
    const QJsonValue additional = schema.value(QStringLiteral("additionalProperties"));
    const bool closed = schema.contains(QStringLiteral("properties"))
            && !(additional.isBool() && additional.toBool()) && !additional.isObject();
    if (!closed)
        return { };
    const QJsonObject props = schema.value(QStringLiteral("properties")).toObject();
    for (auto it = args.begin(); it != args.end(); ++it) {
        if (props.contains(it.key()))
            continue;
        if (props.isEmpty()) {
            return QStringLiteral("unknown argument '%1': this tool takes no arguments")
                    .arg(it.key());
        }
        return QStringLiteral("unknown argument '%1' (the arguments are: %2)")
                .arg(it.key(), props.keys().join(QLatin1StringView(", ")));
    }
    return { };
}

/// @brief Checks one argument against its property schema (type and enum). @return An error message, or empty.
static QString checkArgument(const QString &name, const QJsonValue &v, const QJsonObject &prop)
{
    QStringList types;
    const QJsonValue t = prop.value(QStringLiteral("type"));
    if (t.isString()) {
        types << t.toString();
    } else {
        for (const auto &tv : t.toArray())
            types << tv.toString();
    }
    const bool typeOk = types.isEmpty()
            || std::any_of(types.cbegin(), types.cend(),
                           [&v](const QString &type) { return hasSchemaType(v, type); });
    if (!typeOk) {
        return QStringLiteral("argument '%1' must be of type %2")
                .arg(name, types.join(QLatin1StringView(" or ")));
    }

    const QJsonArray allowed = prop.value(QStringLiteral("enum")).toArray();
    if (!allowed.isEmpty() && !allowed.contains(v)) {
        QStringList names;
        for (const auto &a : allowed)
            names << a.toVariant().toString();
        return QStringLiteral("argument '%1' must be one of: %2")
                .arg(name, names.join(QLatin1StringView(", ")));
    }
    return { };
}

/// @brief Minimal JSON Schema check: unknown arguments, required properties, and
///        the type and enum of each argument. Enough to give the model a useful
///        error before a handler sees bad input.
/// @return An error message, or an empty string if the arguments are acceptable.
static QString validateArguments(const QJsonObject &schema, const QJsonObject &args)
{
    if (QString error = unknownArgument(schema, args); !error.isEmpty())
        return error;

    const QJsonArray required = schema.value(QStringLiteral("required")).toArray();
    for (const auto &r : required) {
        if (!args.contains(r.toString()))
            return QStringLiteral("missing required argument '%1'").arg(r.toString());
    }

    const QJsonObject props = schema.value(QStringLiteral("properties")).toObject();
    for (auto it = args.begin(); it != args.end(); ++it) {
        const QJsonObject prop = props.value(it.key()).toObject();
        if (prop.isEmpty() || it.value().isNull())
            continue; // undescribed, or explicit null meaning "not given"
        if (QString error = checkArgument(it.key(), it.value(), prop); !error.isEmpty())
            return error;
    }
    return { };
}

// ---------------------------------------------------------------------------
// ToolCall
// ---------------------------------------------------------------------------

ToolCallPrivate::~ToolCallPrivate()
{
    if (!finished) {
        finish(ToolResult::error(QStringLiteral("Internal error: the tool handler for '%1' "
                                                "did not produce a result.")
                                         .arg(toolName)));
    }
}

void ToolCallPrivate::finish(const ToolResult &result)
{
    complete(result, false);
}

bool ToolCallPrivate::expire(const ToolResult &result)
{
    return complete(result, true);
}

bool ToolCallPrivate::complete(const ToolResult &result, bool onlyIfNotStarted)
{
    ReplyFunction deliver;
    QObject *ctx = nullptr;
    bool send = false;
    {
        const std::scoped_lock lock(mutex);
        if (finished || (onlyIfNotStarted && started))
            return false;
        finished = true;
        send = !cancelled;
        deliver = std::exchange(reply, nullptr);
        cancelHandlers.clear();
        ctx = std::exchange(context, nullptr);
    }
    // The bookkeeping and the reply belong to the server's thread: done right
    // away when finishing there (as always), posted when a handler finishes
    // from another thread.
    ToolResult delivered = result;
    if (!renamedFrom.isEmpty()) {
        delivered.addText(
                QStringLiteral("Note: `%1` is now `%2`; the old name works until Sonde 0.6.")
                        .arg(renamedFrom, toolName));
    }
    const QJsonObject response =
            send ? JsonRpc::result(requestId, delivered.toJson()) : QJsonObject();
    if (link) {
        link->run([weak = session, key = requestKey, deliver = std::move(deliver), send, response] {
            if (const auto s = weak.lock())
                s->activeCalls.remove(key);
            if (send && deliver)
                deliver(response);
        });
    }
    if (ctx)
        ctx->deleteLater(); // safe from any thread; deleted on its own thread
    return true;
}

void ToolCallPrivate::cancel()
{
    QList<std::function<void()>> handlers;
    {
        const std::scoped_lock lock(mutex);
        if (finished || cancelled)
            return;
        cancelled = true;
        handlers = std::exchange(cancelHandlers, { });
    }
    // Outside the lock: a handler may call ToolCall functions. A cancelled call
    // gets no reply, so a finish() from another thread meanwhile sends nothing.
    // The callbacks belong to the server's thread, like the handler: run there
    // (inline if already there, posted from the worker in WorkerThread mode).
    const auto runHandlers = [handlers] {
        for (const auto &h : handlers)
            h();
    };
    if (guiLink) {
        guiLink->run(runHandlers);
    } else {
        runHandlers();
    }
    finish(ToolResult::error(QStringLiteral("Cancelled")));
}

QString ToolCall::toolName() const
{
    return d ? d->toolName : QString();
}
QJsonObject ToolCall::arguments() const
{
    return d ? d->arguments : QJsonObject();
}
QString ToolCall::sessionId() const
{
    return d ? d->sessionId : QString();
}
bool ToolCall::isFinished() const
{
    return !d || d->finished;
}
bool ToolCall::isCancelled() const
{
    return d && d->cancelled;
}
QObject *ToolCall::context() const
{
    if (!d)
        return nullptr;
    const std::scoped_lock lock(d->mutex);
    return d->context;
}

void ToolCall::finish(const ToolResult &result) const
{
    if (d)
        d->finish(result);
}

void ToolCall::reportProgress(double progress, double total, const QString &message) const
{
    if (!d || d->finished || d->progressToken.isUndefined() || d->progressToken.isNull()
        || !d->link)
        return;
    QJsonObject params{ { QStringLiteral("progressToken"), d->progressToken },
                        { QStringLiteral("progress"), progress } };
    if (total >= 0)
        params.insert(QStringLiteral("total"), total);
    if (!message.isEmpty())
        params.insert(QStringLiteral("message"), message);
    // Sessions belong to the server's thread.
    d->link->run([server = d->server, weak = d->session, params] {
        const auto s = weak.lock();
        if (server && s)
            server->d->notify(*s, QStringLiteral("notifications/progress"), params);
    });
}

void ToolCall::onCancelled(std::function<void()> callback) const
{
    if (!d)
        return;
    const std::scoped_lock lock(d->mutex);
    if (d->finished || d->cancelled)
        return;
    d->cancelHandlers.append(std::move(callback));
}

// ---------------------------------------------------------------------------
// ServerPrivate
// ---------------------------------------------------------------------------

ServerPrivate::ServerPrivate(Server *server)
    : q(server), homeLink(std::make_shared<HomeLink>(server)), ioLink(homeLink)
{
    if (Environment::intValue("SONDE_THREADED") != 0)
        threading = ServerThreading::WorkerThread;
    name = QCoreApplication::applicationName();
    if (name.isEmpty())
        name = QStringLiteral("qt-application");
    version = QCoreApplication::applicationVersion();
    if (version.isEmpty())
        version = QStringLiteral("0.0.0");
    publishCatalog();
    // Until the worker starts, the sessions' thread is this one.
    eventBuffer->setFlush(ioLink, [this] { flushEvents(); });
}

ServerPrivate::~ServerPrivate() = default;

void ServerPrivate::ensureIoThread()
{
    if (threading != ServerThreading::WorkerThread || ioThread)
        return;
    ioThread = std::make_unique<QThread>();
    ioThread->setObjectName(QStringLiteral("sonde-io"));
    ioContext = new QObject;
    ioContext->moveToThread(ioThread.get());
    ioLink = std::make_shared<HomeLink>(ioContext, ioThread.get());
    eventBuffer->setFlush(ioLink, [this] { flushEvents(); });
    // The heartbeat: how the worker knows how long this thread hasn't run its event loop.
    lastGuiTickMs = nowMs();
    auto *heartbeat = new QTimer(q);
    heartbeat->setTimerType(Qt::PreciseTimer);
    QObject::connect(heartbeat, &QTimer::timeout, q, [this] { lastGuiTickMs = nowMs(); });
    heartbeat->start(kHeartbeatMs);
    ioThread->start();
}

ToolResult ServerPrivate::appStatus() const
{
    const bool worker = ioThread != nullptr;
    const qint64 now = nowMs();
    const qint64 unresponsive = guiUnresponsiveMs();
    // Calls posted to the server's thread that it hasn't started yet.
    int waiting = 0;
    qint64 oldest = 0;
    for (const SessionPtr &s : sessions) {
        for (const auto &weak : s->activeCalls) {
            const auto c = weak.lock();
            if (!c || c->started || c->finished || c->postedAtMs == 0)
                continue;
            ++waiting;
            oldest = qMax(oldest, now - c->postedAtMs);
        }
    }
    const bool responding = unresponsive <= kRespondingMs;
    QString text;
    if (!worker) {
        text = QStringLiteral("GuiThread mode: this answer comes from the main thread, so it is "
                              "responding. (With SONDE_THREADED=1, or Server::setThreading(), "
                              "app_status can also answer while the main thread is blocked.)");
    } else if (responding) {
        text = QStringLiteral("WorkerThread mode: the main thread is responding.");
    } else {
        text = QStringLiteral(
                       "WorkerThread mode: the main thread has not responded for %1 s. It is "
                       "probably blocked; calls that need it wait, and fail after %2 s.")
                       .arg(static_cast<double>(unresponsive) / 1000.0, 0, 'f', 1)
                       .arg(static_cast<double>(limits.guiResponseTimeoutMs) / 1000.0, 0, 'f', 1);
    }
    if (waiting > 0) {
        text += QStringLiteral(" %1 call(s) are waiting for it, the oldest for %2 s.")
                        .arg(waiting)
                        .arg(static_cast<double>(oldest) / 1000.0, 0, 'f', 1);
    }
    // The last blocks that ended, if a stalls source is installed (the buffer is thread-safe).
    EventFilter stallFilter;
    stallFilter.sources << QStringLiteral("stalls");
    const QList<Event> stalls = queryEvents(stallFilter, kRecentStalls, true);
    QJsonArray recentStalls;
    for (const Event &e : stalls)
        recentStalls.append(e.toJson());
    if (!stalls.isEmpty())
        text += QStringLiteral("\nRecent stalls:\n") + formatEvents(stalls);
    return ToolResult::text(text).setStructuredContent(
            { { QStringLiteral("threading"),
                worker ? QStringLiteral("WorkerThread") : QStringLiteral("GuiThread") },
              { QStringLiteral("mainThreadResponding"), responding },
              { QStringLiteral("mainThreadUnresponsiveMs"), unresponsive },
              { QStringLiteral("callsWaitingToStart"), waiting },
              { QStringLiteral("oldestWaitingMs"), oldest },
              { QStringLiteral("sessions"), static_cast<int>(sessions.size()) },
              { QStringLiteral("guiResponseTimeoutMs"), limits.guiResponseTimeoutMs },
              { QStringLiteral("recentStalls"), recentStalls } });
}

qint64 ServerPrivate::nowMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

qint64 ServerPrivate::guiUnresponsiveMs() const
{
    if (!ioThread)
        return 0;
    return qMax<qint64>(0, nowMs() - lastGuiTickMs - kHeartbeatMs);
}

QString ServerPrivate::notRespondingMessage(const QString &what) const
{
    const qint64 ms = qMax<qint64>(guiUnresponsiveMs(), limits.guiResponseTimeoutMs);
    return QStringLiteral(
                   "The application's main thread has not responded for %1 s, so %2 could not "
                   "run. It is probably blocked (a long computation, a synchronous call or a "
                   "deadlock). app_status reports how long; the stalls events say when it "
                   "recovers.")
            .arg(static_cast<double>(ms) / 1000.0, 0, 'f', 1)
            .arg(what);
}

void ServerPrivate::armStartTimeout(const std::shared_ptr<ToolCallPrivate> &call) const
{
    if (!ioThread || limits.guiResponseTimeoutMs <= 0)
        return;
    QTimer::singleShot(limits.guiResponseTimeoutMs, ioObject(),
                       [this, weak = std::weak_ptr<ToolCallPrivate>(call)] {
                           if (const auto c = weak.lock()) {
                               c->expire(ToolResult::error(notRespondingMessage(
                                       QLatin1Char('`') + c->toolName + QLatin1Char('`'))));
                           }
                       });
}

void ServerPrivate::addThreadSafeTool(const ToolDefinition &definition, AsyncToolHandler handler)
{
    tools.insert(definition.name, { definition, std::move(handler), true });
    publishCatalog();
    scheduleListChanged(QStringLiteral("notifications/tools/list_changed"));
}

void ServerPrivate::addThreadSafeResource(const ResourceDefinition &definition,
                                          ResourceReader reader)
{
    Q_ASSERT(!definition.uri.isEmpty());
    resources.insert(definition.uri, { definition, std::move(reader), true });
    publishCatalog();
    scheduleListChanged(QStringLiteral("notifications/resources/list_changed"));
}

void ServerPrivate::runOnIo(const std::function<void()> &fn) const
{
    if (!ioThread || QThread::currentThread() == ioThread.get()) {
        fn();
        return;
    }
    // Waiting is safe because the worker never waits for this thread (design 0015, rule 3).
    // The hand-over mutex is taken on both sides, in both directions (before the
    // call and after it), so ThreadSanitizer sees what Qt's blocking queued
    // connection orders: our writes before fn, fn's writes before we read them.
    auto &handOver = HomeLink::handOverMutex();
    {
        const std::scoped_lock lock(handOver);
    }
    QMetaObject::invokeMethod(
            ioContext,
            [&fn, &handOver] {
                {
                    const std::scoped_lock lock(handOver);
                }
                fn();
                const std::scoped_lock lock(handOver);
            },
            Qt::BlockingQueuedConnection);
    const std::scoped_lock lock(handOver);
}

void ServerPrivate::stopIoThread()
{
    if (!ioThread)
        return;
    ioThread->quit();
    ioThread->wait();
    delete ioContext; // its thread has finished, so it can be deleted from here
    ioContext = nullptr;
    ioThread.reset();
}

SessionPtr ServerPrivate::createSession(const QString &transport)
{
    if (sessions.size() >= limits.maxSessions)
        return nullptr;
    auto s = std::make_shared<Session>();
    s->id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    s->transport = transport;
    s->lastActivity.start();
    sessions.insert(s->id, s);
    sessionCounter = static_cast<int>(sessions.size());
    return s;
}

void ServerPrivate::endSession(const QString &id)
{
    const SessionPtr s = sessions.take(id);
    if (!s)
        return;
    sessionCounter = static_cast<int>(sessions.size());
    s->notify = nullptr;
    const auto calls = s->activeCalls;
    for (const auto &weak : calls) {
        if (const auto c = weak.lock())
            c->cancel();
    }
    if (http)
        http->sessionEnded(id);
    if (!s->protocolVersion.isEmpty()) {
        // Signals are emitted on the server's thread, whichever thread the session lived on.
        homeLink->run([server = QPointer<Server>(q), id] {
            if (server)
                Q_EMIT server->sessionEnded(id);
        });
    }
}

void ServerPrivate::notify(Session &session, const QString &method, const QJsonObject &params)
{
    if (session.notify)
        session.notify(JsonRpc::notification(method, params));
}

void ServerPrivate::broadcast(const QString &method, const QJsonObject &params)
{
    const auto all = sessions;
    for (const SessionPtr &s : all) {
        if (!s->protocolVersion.isEmpty())
            notify(*s, method, params);
    }
}

void ServerPrivate::scheduleListChanged(const QString &method)
{
    // Coalesced on the sessions' thread, which sends them.
    ioLink->run([this, method] {
        const bool first = pendingListChanged.isEmpty();
        pendingListChanged.insert(method);
        if (!first)
            return;
        QTimer::singleShot(0, ioObject(), [this] {
            // Through ioLink again: a change made before the worker started (addTool()
            // before listen*()) scheduled this on the server's thread, and the worker
            // may own the sessions by now. Broadcasting from here would write to its
            // sockets from the wrong thread.
            ioLink->run([this] {
                const auto methods = std::exchange(pendingListChanged, { });
                for (const QString &m : methods)
                    broadcast(m, { });
            });
        });
    });
}

void ServerPrivate::handleMessage(const SessionPtr &session, const QJsonObject &message,
                                  const ReplyFunction &reply)
{
    session->lastActivity.restart();
    const QString method = message.value(QStringLiteral("method")).toString();
    const QJsonValue id = message.value(QStringLiteral("id"));
    const QJsonObject params = message.value(QStringLiteral("params")).toObject();

    // Classify exactly as the transports do (JsonRpc::expectsResponse), since they
    // decide whether a reply function is passed at all.
    if (!JsonRpc::expectsResponse(message)) {
        // A notification, or a response to a server->client request (we never
        // send any; ignored, even if it also carries a "method").
        if (!message.contains(QStringLiteral("id")) && !method.isEmpty())
            handleNotification(*session, method, params);
        return;
    }
    if (!reply)
        return; // defensive: a request with nowhere to send the answer
    if (method.isEmpty()) {
        reply(JsonRpc::error(id, JsonRpc::InvalidRequest,
                             QStringLiteral("Invalid JSON-RPC message")));
        return;
    }
    if (method == QLatin1StringView("tools/call")) {
        handleToolsCall(session, id, params, reply); // may answer later
        return;
    }
    if (method == QLatin1StringView("resources/read")) {
        startResourceRead(id, params, reply); // may answer later
        return;
    }
    reply(handleRequest(*session, method, id, params));
}

void ServerPrivate::startResourceRead(const QJsonValue &id, const QJsonObject &params,
                                      const ReplyFunction &reply)
{
    const auto snapshot = currentCatalog();
    if (const auto r = snapshot->threadSafeResources.constFind(
                params.value(QStringLiteral("uri")).toString());
        r != snapshot->threadSafeResources.cend()) {
        // Read right here, on the sessions' thread, whatever the server's thread is doing.
        reply(resourceResponse(id, r->first, r->second(r->first.uri)));
        return;
    }
    // Other readers belong to the server's thread, like tool handlers: read there,
    // answer here (both inline in GuiThread mode, so it is answered at once).
    // 0: waiting; 1: started on the server's thread; 2: timed out. Exactly one of
    // the reader and the timeout gets to answer.
    const auto state = std::make_shared<std::atomic<int>>(0);
    homeLink->run([this, id, params, reply, state, io = ioLink] {
        int waiting = 0;
        if (!state->compare_exchange_strong(waiting, 1))
            return;
        const QJsonObject response = handleResourcesRead(id, params);
        io->run([reply, response] { reply(response); });
    });
    if (ioThread && limits.guiResponseTimeoutMs > 0) {
        const QString uri = params.value(QStringLiteral("uri")).toString();
        QTimer::singleShot(limits.guiResponseTimeoutMs, ioObject(), [this, id, uri, reply, state] {
            int waiting = 0;
            if (state->compare_exchange_strong(waiting, 2)) {
                reply(JsonRpc::error(id, JsonRpc::InternalError,
                                     notRespondingMessage(QStringLiteral("reading %1").arg(uri))));
            }
        });
    }
}

void ServerPrivate::handleNotification(Session &session, const QString &method,
                                       const QJsonObject &params)
{
    if (method == QLatin1StringView("notifications/initialized")) {
        session.initialized = true;
    } else if (method == QLatin1StringView("notifications/cancelled")) {
        const QString key = requestKey(params.value(QStringLiteral("requestId")));
        if (const auto call = session.activeCalls.value(key).lock())
            call->cancel();
    }
}

QJsonObject ServerPrivate::handleRequest(Session &session, const QString &method,
                                         const QJsonValue &id, const QJsonObject &params)
{
    using Handler = std::function<QJsonValue(ServerPrivate *, Session &, const QJsonObject &)>;
    const auto empty = [](ServerPrivate *, Session &, const QJsonObject &) -> QJsonValue {
        return QJsonObject();
    };
    static const QHash<QString, Handler> handlers{
        { QStringLiteral("initialize"),
          [](ServerPrivate *d, Session &s, const QJsonObject &p) -> QJsonValue {
              const bool first = s.protocolVersion.isEmpty();
              QJsonObject result = d->handleInitialize(s, p);
              if (first) {
                  d->homeLink->run(
                          [server = QPointer<Server>(d->q), id = s.id, info = s.clientInfo] {
                              if (server)
                                  Q_EMIT server->sessionStarted(id, info);
                          });
              }
              return result;
          } },
        { QStringLiteral("ping"), empty },
        { QStringLiteral("tools/list"),
          [](ServerPrivate *d, Session &, const QJsonObject &) -> QJsonValue {
              return QJsonObject{ { QStringLiteral("tools"), d->currentCatalog()->toolsList } };
          } },
        { QStringLiteral("resources/list"),
          [](ServerPrivate *d, Session &, const QJsonObject &) -> QJsonValue {
              return QJsonObject{ { QStringLiteral("resources"),
                                    d->currentCatalog()->resourcesList } };
          } },
        { QStringLiteral("resources/templates/list"),
          [](ServerPrivate *, Session &, const QJsonObject &) -> QJsonValue {
              return QJsonObject{ { QStringLiteral("resourceTemplates"), QJsonArray() } };
          } },
        { QStringLiteral("resources/subscribe"),
          [](ServerPrivate *, Session &s, const QJsonObject &p) -> QJsonValue {
              s.subscriptions.insert(p.value(QStringLiteral("uri")).toString());
              return QJsonObject();
          } },
        { QStringLiteral("resources/unsubscribe"),
          [](ServerPrivate *, Session &s, const QJsonObject &p) -> QJsonValue {
              s.subscriptions.remove(p.value(QStringLiteral("uri")).toString());
              return QJsonObject();
          } },
        { QStringLiteral("logging/setLevel"),
          [](ServerPrivate *, Session &s, const QJsonObject &p) -> QJsonValue {
              const auto level = logLevelFromName(p.value(QStringLiteral("level")).toString());
              if (!level)
                  return QJsonValue::Undefined; // invalid params
              s.logLevel = *level;
              return QJsonObject();
          } },
    };

    const auto it = handlers.constFind(method);
    if (it == handlers.cend()) {
        return JsonRpc::error(id, JsonRpc::MethodNotFound,
                              QStringLiteral("Method not found: %1").arg(method));
    }
    const QJsonValue result = (*it)(this, session, params);
    if (result.isUndefined()) {
        return JsonRpc::error(id, JsonRpc::InvalidParams,
                              QStringLiteral("Invalid parameters for %1").arg(method));
    }
    return JsonRpc::result(id, result);
}

QJsonObject ServerPrivate::handleInitialize(Session &session, const QJsonObject &params) const
{
    const QString requested = params.value(QStringLiteral("protocolVersion")).toString();
    const QStringList &supported = supportedProtocolVersions();
    session.protocolVersion = supported.contains(requested) ? requested : supported.first();
    session.clientInfo = params.value(QStringLiteral("clientInfo")).toObject();
    session.clientCapabilities = params.value(QStringLiteral("capabilities")).toObject();

    const QJsonObject capabilities{
        { QStringLiteral("tools"), QJsonObject{ { QStringLiteral("listChanged"), true } } },
        { QStringLiteral("resources"),
          QJsonObject{ { QStringLiteral("subscribe"), true },
                       { QStringLiteral("listChanged"), true } } },
        { QStringLiteral("logging"), QJsonObject() },
    };
    const auto c = currentCatalog();
    QJsonObject result{
        { QStringLiteral("protocolVersion"), session.protocolVersion },
        { QStringLiteral("capabilities"), capabilities },
        { QStringLiteral("serverInfo"),
          QJsonObject{ { QStringLiteral("name"), c->name },
                       { QStringLiteral("version"), c->version } } },
    };
    if (!c->instructions.isEmpty())
        result.insert(QStringLiteral("instructions"), c->instructions);
    return result;
}

void ServerPrivate::handleToolsCall(const SessionPtr &session, const QJsonValue &id,
                                    const QJsonObject &params, const ReplyFunction &reply) const
{
    QString toolName = params.value(QStringLiteral("name")).toString();
    const auto c = currentCatalog();
    auto it = c->tools.constFind(toolName);
    QString renamedFrom;
    if (it == c->tools.cend()) {
        // A name from before Sonde 0.5, still accepted, unlisted, until 0.6 (design 0027).
        if (const QStringView renamed = renamedTool(toolName); !renamed.isEmpty()) {
            renamedFrom = std::exchange(toolName, renamed.toString());
            it = c->tools.constFind(toolName);
        }
    }
    if (it == c->tools.cend()) {
        reply(JsonRpc::error(id, JsonRpc::InvalidParams,
                             QStringLiteral("Unknown tool: %1").arg(toolName)));
        return;
    }

    if (session->activeCalls.size() >= limits.maxConcurrentToolCalls) {
        reply(JsonRpc::result(
                id,
                ToolResult::error(QStringLiteral("Too many tool calls in progress (limit %1); wait "
                                                 "for some to finish")
                                          .arg(limits.maxConcurrentToolCalls))
                        .toJson()));
        return;
    }

    const QJsonValue rawArgs = params.value(QStringLiteral("arguments"));
    if (!rawArgs.isUndefined() && !rawArgs.isNull() && !rawArgs.isObject()) {
        reply(JsonRpc::error(id, JsonRpc::InvalidParams,
                             QStringLiteral("'arguments' must be an object")));
        return;
    }
    const QJsonObject args = rawArgs.toObject();

    // Input validation failures are reported as tool errors so the model can
    // correct itself.
    const QString validationError = validateArguments(it->inputSchema, args);
    if (!validationError.isEmpty()) {
        reply(JsonRpc::result(
                id,
                ToolResult::error(QStringLiteral("Invalid arguments: ") + validationError)
                        .toJson()));
        return;
    }

    const auto call = std::make_shared<ToolCallPrivate>();
    call->server = q;
    call->link = ioLink;
    call->guiLink = homeLink;
    call->session = session;
    call->sessionId = session->id;
    call->toolName = toolName;
    call->renamedFrom = std::move(renamedFrom);
    call->arguments = args;
    call->requestId = id;
    call->requestKey = requestKey(id);
    call->progressToken =
            params.value(QStringLiteral("_meta")).toObject().value(QStringLiteral("progressToken"));
    call->reply = reply;
    session->activeCalls.insert(call->requestKey, call);
    if (const auto h = c->threadSafeHandlers.constFind(toolName);
        h != c->threadSafeHandlers.cend()) {
        // Runs right here, on the sessions' thread, whatever the server's thread is doing.
        {
            const std::scoped_lock lock(call->mutex);
            call->started = true;
            call->context = new QObject;
        }
        (*h)(ToolCall(call));
        return;
    }
    call->postedAtMs = nowMs();
    // The handler runs on the server's thread: inline in GuiThread mode, posted from the worker.
    homeLink->run([this, call] { startToolCall(call); });
    armStartTimeout(call);
}

void ServerPrivate::startToolCall(const std::shared_ptr<ToolCallPrivate> &call) const
{
    const auto it = tools.constFind(call->toolName);
    if (it == tools.cend()) {
        // Removed after dispatch read the catalog.
        call->finish(ToolResult::error(QStringLiteral("Unknown tool: %1").arg(call->toolName)));
        return;
    }
    {
        const std::scoped_lock lock(call->mutex);
        if (call->finished || call->cancelled)
            return; // cancelled, or timed out (expire()), while it waited
        call->started = true;
        call->context = new QObject; // on the server's thread, where handlers use it
    }
    const AsyncToolHandler handler = it->handler; // copy: the tool may be removed by the call
    handler(ToolCall(call));
}

void ServerPrivate::publishCatalog()
{
    auto c = std::make_shared<Catalog>();
    c->name = name;
    c->version = version;
    c->instructions = instructions;
    for (const auto &t : std::as_const(tools)) {
        c->toolsList.append(t.definition.toJson());
        c->tools.insert(t.definition.name, t.definition);
        if (t.threadSafe)
            c->threadSafeHandlers.insert(t.definition.name, t.handler);
    }
    for (const auto &r : std::as_const(resources)) {
        c->resourcesList.append(r.definition.toJson());
        if (r.threadSafe)
            c->threadSafeResources.insert(r.definition.uri, { r.definition, r.reader });
    }
    const std::scoped_lock lock(catalogMutex);
    catalog = std::move(c);
}

std::shared_ptr<const Catalog> ServerPrivate::currentCatalog() const
{
    const std::scoped_lock lock(catalogMutex);
    return catalog;
}

QJsonObject ServerPrivate::handleResourcesRead(const QJsonValue &id,
                                               const QJsonObject &params) const
{
    const QString uri = params.value(QStringLiteral("uri")).toString();
    const auto it = resources.constFind(uri);
    if (it == resources.cend()) {
        return JsonRpc::error(id, -32002, QStringLiteral("Resource not found"),
                              QJsonObject{ { QStringLiteral("uri"), uri } });
    }

    return resourceResponse(id, it->definition, it->reader(uri));
}

QJsonObject ServerPrivate::resourceResponse(const QJsonValue &id,
                                            const ResourceDefinition &definition,
                                            const ResourceContents &c)
{
    QJsonObject content{ { QStringLiteral("uri"), definition.uri } };
    const QString mime = c.mimeType.isEmpty() ? definition.mimeType : c.mimeType;
    if (!mime.isEmpty())
        content.insert(QStringLiteral("mimeType"), mime);
    if (c.isBinary) {
        content.insert(QStringLiteral("blob"), QString::fromLatin1(c.blob.toBase64()));
    } else {
        content.insert(QStringLiteral("text"), c.text);
    }
    return JsonRpc::result(id,
                           QJsonObject{ { QStringLiteral("contents"), QJsonArray{ content } } });
}

// ---------------------------------------------------------------------------
// Server
// ---------------------------------------------------------------------------

Server::Server(QObject *parent) : QObject(parent), d(std::make_unique<ServerPrivate>(this)) { }

Server::~Server()
{
    // No signals from a half-destroyed object: block them before tearing down
    // the transports, whose destructors end their sessions. A receiver may be
    // our parent, already partly destroyed (QObject deletes children last).
    const QSignalBlocker blocker(this);
    // Close the transports and end the sessions on their thread (cancelling
    // their calls), then stop the worker, if there is one.
    close();
    d->stopIoThread();
    // Cancel callbacks posted by the worker while it ended the sessions run now,
    // before the registries go (design 0015, "Starting and stopping").
    QCoreApplication::sendPostedEvents(this);
    // From here on, posts from other threads (a call finished on a worker
    // thread, say) are dropped instead of reaching this half-destroyed object.
    // Code on this thread still runs inline.
    d->homeLink->clear();
    d->ioLink->clear();
    d->eventBuffer->setFlush(nullptr, { }); // sources on other threads may still record
}

bool Server::setThreading(ServerThreading threading)
{
    if (d->ioThread || d->http || d->local) {
        qWarning("Sonde: setThreading() must be called before the first listen*() call");
        return false;
    }
    d->threading = threading;
    return true;
}

ServerThreading Server::threading() const
{
    return d->threading;
}

void Server::setServerInfo(const QString &name, const QString &version)
{
    d->name = name;
    d->version = version;
    d->publishCatalog();
}

QString Server::serverName() const
{
    return d->name;
}
QString Server::serverVersion() const
{
    return d->version;
}

void Server::setInstructions(const QString &instructions)
{
    d->instructions = instructions;
    d->publishCatalog();
}

void Server::appendInstructions(const QString &paragraph)
{
    if (d->instructions.contains(paragraph))
        return;
    if (!d->instructions.isEmpty())
        d->instructions += QStringLiteral("\n\n");
    d->instructions += paragraph;
    d->publishCatalog();
}

QString Server::instructions() const
{
    return d->instructions;
}

bool Server::listenHttp(const QHostAddress &address, quint16 port, const QString &path)
{
    d->ensureIoThread();
    bool ok = false;
    // The transport lives, and is created, on the sessions' thread.
    d->runOnIo([&] {
        // Keep the current listener until the new one is up, so a failed attempt
        // changes nothing. Restarting on the same port has to release it first.
        if (d->http && port != 0 && port == d->http->port())
            d->http.reset();
        auto transport = std::make_unique<HttpTransport>(d.get());
        transport->setAuthToken(d->httpToken);
        if (!transport->listen(address, port, path))
            return;
        d->http = std::move(transport);
        ok = true;
    });
    return ok;
}

bool Server::isListeningHttp() const
{
    bool listening = false;
    d->runOnIo([&] { listening = d->http != nullptr; });
    return listening;
}
quint16 Server::httpPort() const
{
    quint16 port = 0;
    d->runOnIo([&] { port = d->http ? d->http->port() : 0; });
    return port;
}

QUrl Server::httpUrl() const
{
    QUrl url;
    d->runOnIo([&] { url = d->httpUrlOnIo(); });
    return url;
}

QUrl ServerPrivate::httpUrlOnIo() const
{
    if (!http)
        return { };
    QHostAddress addr = http->address();
    if (addr == QHostAddress::Any || addr == QHostAddress::AnyIPv4
        || addr == QHostAddress::LocalHost) {
        addr = QHostAddress(QHostAddress::LocalHost);
    } else if (addr == QHostAddress::AnyIPv6) {
        addr = QHostAddress(QHostAddress::LocalHostIPv6);
    }
    QUrl url;
    url.setScheme(QStringLiteral("http"));
    url.setHost(addr.toString());
    url.setPort(http->port());
    url.setPath(http->path());
    return url;
}

void Server::setHttpAuthToken(const QString &token)
{
    d->runOnIo([&] {
        d->httpToken = token;
        if (d->http)
            d->http->setAuthToken(token);
    });
}

bool Server::listenLocal(const QString &name)
{
    d->ensureIoThread();
    bool ok = false;
    d->runOnIo([&] {
        // As in listenHttp(): keep the current listener unless the new one is up,
        // except when restarting on the same name, which must be released first.
        if (d->local && d->local->serverName() == name)
            d->local.reset();
        auto transport = std::make_unique<LocalTransport>(d.get());
        if (!transport->listen(name))
            return;
        d->local = std::move(transport);
        ok = true;
    });
    return ok;
}

bool Server::isListeningLocal() const
{
    bool listening = false;
    d->runOnIo([&] { listening = d->local != nullptr; });
    return listening;
}
QString Server::localServerName() const
{
    QString name;
    d->runOnIo([&] { name = d->local ? d->local->fullServerName() : QString(); });
    return name;
}

namespace {

/// @brief Where a SONDE_HTTP value asks to listen: `<port>`, `<host>:<port>`, with
///        `{instance}` in place of the port (designs 0018 and 0019).
struct HttpSetting
{
    QHostAddress host{ QHostAddress::LocalHost }; ///< Address to bind.
    quint16 port = 0; ///< Port to bind.
};

/// @brief The host part of a SONDE_HTTP value (127.0.0.1, with a warning, if it is invalid).
QHostAddress httpHost(QString hostPart)
{
    if (hostPart.startsWith(QLatin1Char('[')) && hostPart.endsWith(QLatin1Char(']')))
        hostPart = hostPart.mid(1, hostPart.size() - 2);
    if (hostPart == QLatin1StringView("localhost"))
        return { QHostAddress::LocalHost };
    if (QHostAddress parsed; parsed.setAddress(hostPart))
        return parsed;
    qWarning("Sonde: invalid host in SONDE_HTTP: %s (using 127.0.0.1)", qPrintable(hostPart));
    return { QHostAddress::LocalHost };
}

/// @brief Parses SONDE_HTTP's @p value, warning about what is wrong with it.
///
/// With `{instance}`, the port is the first free one of its range from the
/// key's choice on, so two checkouts whose keys pick the same port don't clash
/// (design 0019).
std::optional<HttpSetting> httpSetting(const QString &value)
{
    QString error;
    const auto range = Instance::portRange(value, &error);
    if (!error.isEmpty()) {
        qWarning("Sonde: %s in SONDE_HTTP: %s", qPrintable(error), qPrintable(value));
        return std::nullopt;
    }
    HttpSetting setting;
    const QString expanded = range ? Instance::expandHttp(value, &error).value_or(value) : value;
    QString portPart = expanded;
    if (const qsizetype colon = expanded.lastIndexOf(QLatin1Char(':')); colon >= 0) {
        setting.host = httpHost(expanded.left(colon));
        portPart = expanded.mid(colon + 1);
    }
    bool ok = false;
    const uint port = portPart.toUInt(&ok);
    if (!ok || port > 65535) {
        qWarning("Sonde: invalid port in SONDE_HTTP: %s", qPrintable(value));
        return std::nullopt;
    }
    setting.port = static_cast<quint16>(port);
    if (range) {
        setting.port = Instance::freePort(setting.host, *range);
        if (setting.port == 0) {
            qWarning("Sonde: cannot listen: no free port in %u-%u for SONDE_HTTP: %s", range->low,
                     range->high, qPrintable(value));
            return std::nullopt;
        }
    }
    return setting;
}

} // namespace

bool Server::listenFromEnvironment()
{
    bool any = false;
    const QString http = Environment::string("SONDE_HTTP").trimmed();
    if (const auto setting = http.isEmpty() ? std::nullopt : httpSetting(http);
        setting && listenHttp(setting->host, setting->port)) {
        if (const QString token = Environment::string("SONDE_TOKEN"); !token.isEmpty())
            setHttpAuthToken(token);
        any = true;
    }

    // {instance} gives each checkout an endpoint of its own (design 0018).
    const QString local = Instance::expandLocal(Environment::string("SONDE_LOCAL").trimmed());
    if (!local.isEmpty() && listenLocal(local))
        any = true;

    return any;
}

void Server::close()
{
    d->runOnIo([this] {
        d->http.reset();
        d->local.reset();
        const auto ids = d->sessions.keys();
        for (const QString &id : ids)
            d->endSession(id);
    });
}

void Server::addTool(const ToolDefinition &definition, ToolHandler handler)
{
    addAsyncTool(definition, [handler = std::move(handler)](const ToolCall &call) {
        call.finish(handler(call.arguments()));
    });
}

void Server::addAsyncTool(const ToolDefinition &definition, AsyncToolHandler handler)
{
    Q_ASSERT(!definition.name.isEmpty());
    d->tools.insert(definition.name, { definition, std::move(handler) });
    d->publishCatalog();
    d->scheduleListChanged(QStringLiteral("notifications/tools/list_changed"));
}

bool Server::removeTool(const QString &name)
{
    if (!d->tools.remove(name))
        return false;
    d->publishCatalog();
    d->scheduleListChanged(QStringLiteral("notifications/tools/list_changed"));
    return true;
}

bool Server::hasTool(const QString &name) const
{
    return d->tools.contains(name);
}
QStringList Server::toolNames() const
{
    return d->tools.keys();
}

void Server::addResource(const ResourceDefinition &definition, ResourceReader reader)
{
    Q_ASSERT(!definition.uri.isEmpty());
    d->resources.insert(definition.uri, { definition, std::move(reader) });
    d->publishCatalog();
    d->scheduleListChanged(QStringLiteral("notifications/resources/list_changed"));
}

bool Server::removeResource(const QString &uri)
{
    if (!d->resources.remove(uri))
        return false;
    d->publishCatalog();
    d->scheduleListChanged(QStringLiteral("notifications/resources/list_changed"));
    return true;
}

void Server::notifyResourceUpdated(const QString &uri)
{
    // Sessions belong to their own thread: posted there (inline in GuiThread mode).
    d->ioLink->run([d = d.get(), uri] {
        const auto all = d->sessions;
        for (const SessionPtr &s : all) {
            if (s->subscriptions.contains(uri)) {
                d->notify(*s, QStringLiteral("notifications/resources/updated"),
                          QJsonObject{ { QStringLiteral("uri"), uri } });
            }
        }
    });
}

void Server::sendLogMessage(LogLevel level, const QString &logger, const QJsonValue &data)
{
    QJsonObject params{ { QStringLiteral("level"), logLevelName(level) },
                        { QStringLiteral("data"), data } };
    if (!logger.isEmpty())
        params.insert(QStringLiteral("logger"), logger);
    // Every event comes through here; sessions belong to their own thread.
    d->ioLink->run([d = d.get(), level, params] {
        const auto all = d->sessions;
        for (const SessionPtr &s : all) {
            if (!s->protocolVersion.isEmpty() && level >= s->logLevel)
                d->notify(*s, QStringLiteral("notifications/message"), params);
        }
    });
}

int Server::sessionCount() const
{
    return d->sessionCounter;
}

void Server::setLimits(const ServerLimits &limits)
{
    d->runOnIo([&] { d->limits = limits; });
}
ServerLimits Server::limits() const
{
    ServerLimits l;
    d->runOnIo([&] { l = d->limits; });
    return l;
}

} // namespace Sonde
