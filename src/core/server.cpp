/// @file server.cpp
/// @brief Server, ServerPrivate dispatch, JSON-RPC helpers and ToolCall.

#include "server_p.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QJsonDocument>
#include <QtCore/QUuid>

namespace QtMcp {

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
    return QJsonObject{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                       {QStringLiteral("id"), id},
                       {QStringLiteral("result"), result}};
}

QJsonObject error(const QJsonValue &id, int code, const QString &message, const QJsonValue &data)
{
    QJsonObject err{{QStringLiteral("code"), code}, {QStringLiteral("message"), message}};
    if (!data.isUndefined() && !data.isNull())
        err.insert(QStringLiteral("data"), data);
    return QJsonObject{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                       {QStringLiteral("id"), id.isUndefined() ? QJsonValue(QJsonValue::Null) : id},
                       {QStringLiteral("error"), err}};
}

QJsonObject notification(const QString &method, const QJsonObject &params)
{
    QJsonObject o{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                  {QStringLiteral("method"), method}};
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
    return QString::fromUtf8(QJsonDocument(QJsonArray{id}).toJson(QJsonDocument::Compact));
}

/// Minimal JSON Schema check: unknown arguments, required properties and top-level
/// property types. Enough to give the model a useful error before a handler sees bad input.
///
/// Unlike JSON Schema, an argument the schema's "properties" doesn't list is an error
/// unless "additionalProperties" allows it (true or a schema): a misspelt argument would
/// otherwise be dropped without a word. A schema with no "properties" accepts anything.
static QString validateArguments(const QJsonObject &schema, const QJsonObject &args)
{
    const QJsonObject props = schema.value(QStringLiteral("properties")).toObject();
    const QJsonValue additional = schema.value(QStringLiteral("additionalProperties"));
    const bool closed = schema.contains(QStringLiteral("properties"))
        && !(additional.isBool() && additional.toBool()) && !additional.isObject();
    if (closed) {
        for (auto it = args.begin(); it != args.end(); ++it) {
            if (props.contains(it.key()))
                continue;
            if (props.isEmpty())
                return QStringLiteral("unknown argument '%1': this tool takes no arguments").arg(it.key());
            return QStringLiteral("unknown argument '%1' (the arguments are: %2)")
                .arg(it.key(), props.keys().join(QLatin1StringView(", ")));
        }
    }

    const QJsonArray required = schema.value(QStringLiteral("required")).toArray();
    for (const auto &r : required) {
        if (!args.contains(r.toString()))
            return QStringLiteral("missing required argument '%1'").arg(r.toString());
    }

    for (auto it = args.begin(); it != args.end(); ++it) {
        const QJsonObject prop = props.value(it.key()).toObject();
        if (prop.isEmpty())
            continue;
        const QJsonValue v = it.value();
        if (v.isNull())
            continue; // treat explicit null as "not given"

        QStringList types;
        const QJsonValue t = prop.value(QStringLiteral("type"));
        if (t.isString()) {
            types << t.toString();
        } else {
            for (const auto &tv : t.toArray())
                types << tv.toString();
}

        if (!types.isEmpty()) {
            bool ok = false;
            for (const QString &type : std::as_const(types)) {
                if ((type == QLatin1StringView("string") && v.isString())
                    || (type == QLatin1StringView("number") && v.isDouble())
                    || (type == QLatin1StringView("integer") && v.isDouble()
                        && v.toDouble() == static_cast<double>(static_cast<qint64>(v.toDouble())))
                    || (type == QLatin1StringView("boolean") && v.isBool())
                    || (type == QLatin1StringView("array") && v.isArray())
                    || (type == QLatin1StringView("object") && v.isObject())) {
                    ok = true;
                    break;
                }
            }
            if (!ok) {
                return QStringLiteral("argument '%1' must be of type %2")
                    .arg(it.key(), types.join(QLatin1StringView(" or ")));
}
        }

        const QJsonArray allowed = prop.value(QStringLiteral("enum")).toArray();
        if (!allowed.isEmpty() && !allowed.contains(v)) {
            QStringList names;
            for (const auto &a : allowed)
                names << a.toVariant().toString();
            return QStringLiteral("argument '%1' must be one of: %2")
                .arg(it.key(), names.join(QLatin1StringView(", ")));
        }
    }
    return {};
}

// ---------------------------------------------------------------------------
// ToolCall
// ---------------------------------------------------------------------------

ToolCallPrivate::~ToolCallPrivate()
{
    if (!finished) {
        finish(ToolResult::error(QStringLiteral("Internal error: the tool handler for '%1' "
                                                "did not produce a result.").arg(toolName)));
}
}

void ToolCallPrivate::finish(const ToolResult &result)
{
    if (finished)
        return;
    finished = true;
    if (const auto s = session.lock())
        s->activeCalls.remove(requestKey);
    if (!cancelled && reply)
        reply(JsonRpc::result(requestId, result.toJson()));
    reply = nullptr;
    cancelHandlers.clear();
    if (context) {
        context->deleteLater();
        context = nullptr;
    }
}

void ToolCallPrivate::cancel()
{
    if (finished || cancelled)
        return;
    cancelled = true;
    const auto handlers = std::exchange(cancelHandlers, {});
    for (const auto &h : handlers)
        h();
    finish(ToolResult::error(QStringLiteral("Cancelled")));
}

QString ToolCall::toolName() const { return d ? d->toolName : QString(); }
QJsonObject ToolCall::arguments() const { return d ? d->arguments : QJsonObject(); }
QString ToolCall::sessionId() const { return d ? d->sessionId : QString(); }
bool ToolCall::isFinished() const { return !d || d->finished; }
bool ToolCall::isCancelled() const { return d && d->cancelled; }
QObject *ToolCall::context() const { return d ? d->context : nullptr; }

void ToolCall::finish(const ToolResult &result) const
{
    if (d)
        d->finish(result);
}

void ToolCall::reportProgress(double progress, double total, const QString &message) const
{
    if (!d || d->finished || d->progressToken.isUndefined() || d->progressToken.isNull() || !d->server)
        return;
    const auto s = d->session.lock();
    if (!s)
        return;
    QJsonObject params{{QStringLiteral("progressToken"), d->progressToken},
                       {QStringLiteral("progress"), progress}};
    if (total >= 0)
        params.insert(QStringLiteral("total"), total);
    if (!message.isEmpty())
        params.insert(QStringLiteral("message"), message);
    d->server->d->notify(*s, QStringLiteral("notifications/progress"), params);
}

void ToolCall::onCancelled(std::function<void()> callback) const
{
    if (!d || d->finished)
        return;
    d->cancelHandlers.append(std::move(callback));
}

// ---------------------------------------------------------------------------
// ServerPrivate
// ---------------------------------------------------------------------------

ServerPrivate::ServerPrivate(Server *q)
    : q(q)
{
    name = QCoreApplication::applicationName();
    if (name.isEmpty())
        name = QStringLiteral("qt-application");
    version = QCoreApplication::applicationVersion();
    if (version.isEmpty())
        version = QStringLiteral("0.0.0");

    listChangedTimer.setSingleShot(true);
    listChangedTimer.setInterval(0);
    QObject::connect(&listChangedTimer, &QTimer::timeout, q, [this] {
        const auto methods = std::exchange(pendingListChanged, {});
        for (const QString &m : methods)
            broadcast(m, {});
    });

    eventResourceTimer.setSingleShot(true);
    eventResourceTimer.setInterval(250);
    QObject::connect(&eventResourceTimer, &QTimer::timeout, q, [this] {
        const auto uris = std::exchange(dirtyEventResources, {});
        for (const QString &uri : uris)
            this->q->notifyResourceUpdated(uri);
    });
}

ServerPrivate::~ServerPrivate() = default;

SessionPtr ServerPrivate::createSession(const QString &transport)
{
    auto s = std::make_shared<Session>();
    s->id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    s->transport = transport;
    s->lastActivity.start();
    sessions.insert(s->id, s);
    return s;
}

void ServerPrivate::endSession(const QString &id)
{
    const SessionPtr s = sessions.take(id);
    if (!s)
        return;
    s->notify = nullptr;
    const auto calls = s->activeCalls;
    for (const auto &weak : calls) {
        if (const auto c = weak.lock())
            c->cancel();
    }
    if (http)
        http->sessionEnded(id);
    if (!s->protocolVersion.isEmpty())
        Q_EMIT q->sessionEnded(id);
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
    pendingListChanged.insert(method);
    listChangedTimer.start();
}

void ServerPrivate::handleMessage(const SessionPtr &session, const QJsonObject &message,
                                  const ReplyFunction &reply)
{
    session->lastActivity.restart();

    const QString method = message.value(QStringLiteral("method")).toString();
    const QJsonValue id = message.value(QStringLiteral("id"));
    const QJsonObject params = message.value(QStringLiteral("params")).toObject();

    if (method.isEmpty()) {
        // A response to a server->client request (we never send any), or junk.
        if (message.contains(QStringLiteral("result")) || message.contains(QStringLiteral("error")))
            return;
        if (reply)
            reply(JsonRpc::error(id, JsonRpc::InvalidRequest, QStringLiteral("Invalid JSON-RPC message")));
        return;
    }

    if (!message.contains(QStringLiteral("id"))) {
        // Notifications.
        if (method == QLatin1StringView("notifications/initialized")) {
            session->initialized = true;
        } else if (method == QLatin1StringView("notifications/cancelled")) {
            const QString key = requestKey(params.value(QStringLiteral("requestId")));
            if (const auto call = session->activeCalls.value(key).lock())
                call->cancel();
        }
        return;
    }

    Q_ASSERT(reply);
    const auto ok = [&](const QJsonValue &result) { reply(JsonRpc::result(id, result)); };

    if (method == QLatin1StringView("initialize")) {
        const bool first = session->protocolVersion.isEmpty();
        ok(handleInitialize(*session, params));
        if (first)
            Q_EMIT q->sessionStarted(session->id, session->clientInfo);
    } else if (method == QLatin1StringView("ping")) {
        ok(QJsonObject());
    } else if (method == QLatin1StringView("tools/list")) {
        QJsonArray list;
        for (const auto &t : std::as_const(tools))
            list.append(t.definition.toJson());
        ok(QJsonObject{{QStringLiteral("tools"), list}});
    } else if (method == QLatin1StringView("tools/call")) {
        handleToolsCall(session, id, params, reply);
    } else if (method == QLatin1StringView("resources/list")) {
        QJsonArray list;
        for (const auto &r : std::as_const(resources))
            list.append(r.definition.toJson());
        ok(QJsonObject{{QStringLiteral("resources"), list}});
    } else if (method == QLatin1StringView("resources/templates/list")) {
        ok(QJsonObject{{QStringLiteral("resourceTemplates"), QJsonArray()}});
    } else if (method == QLatin1StringView("resources/read")) {
        reply(handleResourcesRead(id, params));
    } else if (method == QLatin1StringView("resources/subscribe")) {
        session->subscriptions.insert(params.value(QStringLiteral("uri")).toString());
        ok(QJsonObject());
    } else if (method == QLatin1StringView("resources/unsubscribe")) {
        session->subscriptions.remove(params.value(QStringLiteral("uri")).toString());
        ok(QJsonObject());
    } else if (method == QLatin1StringView("logging/setLevel")) {
        const auto level = logLevelFromName(params.value(QStringLiteral("level")).toString());
        if (!level) {
            reply(JsonRpc::error(id, JsonRpc::InvalidParams, QStringLiteral("Unknown log level")));
            return;
        }
        session->logLevel = *level;
        ok(QJsonObject());
    } else {
        reply(JsonRpc::error(id, JsonRpc::MethodNotFound,
                             QStringLiteral("Method not found: %1").arg(method)));
    }
}

QJsonObject ServerPrivate::handleInitialize(Session &session, const QJsonObject &params)
{
    const QString requested = params.value(QStringLiteral("protocolVersion")).toString();
    const QStringList &supported = supportedProtocolVersions();
    session.protocolVersion = supported.contains(requested) ? requested : supported.first();
    session.clientInfo = params.value(QStringLiteral("clientInfo")).toObject();
    session.clientCapabilities = params.value(QStringLiteral("capabilities")).toObject();

    const QJsonObject capabilities{
        {QStringLiteral("tools"), QJsonObject{{QStringLiteral("listChanged"), true}}},
        {QStringLiteral("resources"), QJsonObject{{QStringLiteral("subscribe"), true},
                                                  {QStringLiteral("listChanged"), true}}},
        {QStringLiteral("logging"), QJsonObject()},
    };
    QJsonObject result{
        {QStringLiteral("protocolVersion"), session.protocolVersion},
        {QStringLiteral("capabilities"), capabilities},
        {QStringLiteral("serverInfo"), QJsonObject{{QStringLiteral("name"), name},
                                                   {QStringLiteral("version"), version}}},
    };
    if (!instructions.isEmpty())
        result.insert(QStringLiteral("instructions"), instructions);
    return result;
}

void ServerPrivate::handleToolsCall(const SessionPtr &session, const QJsonValue &id,
                                    const QJsonObject &params, const ReplyFunction &reply) const
{
    const QString toolName = params.value(QStringLiteral("name")).toString();
    const auto it = tools.constFind(toolName);
    if (it == tools.cend()) {
        reply(JsonRpc::error(id, JsonRpc::InvalidParams, QStringLiteral("Unknown tool: %1").arg(toolName)));
        return;
    }

    const QJsonValue rawArgs = params.value(QStringLiteral("arguments"));
    if (!rawArgs.isUndefined() && !rawArgs.isNull() && !rawArgs.isObject()) {
        reply(JsonRpc::error(id, JsonRpc::InvalidParams, QStringLiteral("'arguments' must be an object")));
        return;
    }
    const QJsonObject args = rawArgs.toObject();

    // Input validation failures are reported as tool errors so the model can
    // correct itself.
    const QString validationError = validateArguments(it->definition.inputSchema, args);
    if (!validationError.isEmpty()) {
        reply(JsonRpc::result(id, ToolResult::error(QStringLiteral("Invalid arguments: ") + validationError).toJson()));
        return;
    }

    auto call = std::make_shared<ToolCallPrivate>();
    call->server = q;
    call->session = session;
    call->sessionId = session->id;
    call->toolName = toolName;
    call->arguments = args;
    call->requestId = id;
    call->requestKey = requestKey(id);
    call->progressToken = params.value(QStringLiteral("_meta")).toObject().value(QStringLiteral("progressToken"));
    call->reply = reply;
    call->context = new QObject;
    session->activeCalls.insert(call->requestKey, call);

    const AsyncToolHandler handler = it->handler; // copy: the tool may be removed by the call
    handler(ToolCall(std::move(call)));
}

QJsonObject ServerPrivate::handleResourcesRead(const QJsonValue &id, const QJsonObject &params) const
{
    const QString uri = params.value(QStringLiteral("uri")).toString();
    const auto it = resources.constFind(uri);
    if (it == resources.cend()) {
        return JsonRpc::error(id, -32002, QStringLiteral("Resource not found"),
                              QJsonObject{{QStringLiteral("uri"), uri}});
}

    const ResourceContents c = it->reader(uri);
    QJsonObject content{{QStringLiteral("uri"), uri}};
    const QString mime = c.mimeType.isEmpty() ? it->definition.mimeType : c.mimeType;
    if (!mime.isEmpty())
        content.insert(QStringLiteral("mimeType"), mime);
    if (c.isBinary) {
        content.insert(QStringLiteral("blob"), QString::fromLatin1(c.blob.toBase64()));
    } else {
        content.insert(QStringLiteral("text"), c.text);
}
    return JsonRpc::result(id, QJsonObject{{QStringLiteral("contents"), QJsonArray{content}}});
}

// ---------------------------------------------------------------------------
// Server
// ---------------------------------------------------------------------------

Server::Server(QObject *parent)
    : QObject(parent)
    , d(std::make_unique<ServerPrivate>(this))
{
}

Server::~Server()
{
    // Tear down transports first so no new messages arrive, then drop
    // sessions silently (no signals from a half-destroyed object).
    d->http.reset();
    d->local.reset();
    const QSignalBlocker blocker(this);
    const auto ids = d->sessions.keys();
    for (const QString &id : ids)
        d->endSession(id);
}

void Server::setServerInfo(const QString &name, const QString &version)
{
    d->name = name;
    d->version = version;
}

QString Server::serverName() const { return d->name; }
QString Server::serverVersion() const { return d->version; }

void Server::setInstructions(const QString &instructions) { d->instructions = instructions; }

void Server::appendInstructions(const QString &paragraph)
{
    if (d->instructions.contains(paragraph))
        return;
    if (!d->instructions.isEmpty())
        d->instructions += QStringLiteral("\n\n");
    d->instructions += paragraph;
}

QString Server::instructions() const { return d->instructions; }

bool Server::listenHttp(const QHostAddress &address, quint16 port, const QString &path)
{
    d->http = std::make_unique<HttpTransport>(d.get());
    d->http->setAuthToken(d->httpToken);
    if (!d->http->listen(address, port, path)) {
        d->http.reset();
        return false;
    }
    return true;
}

bool Server::isListeningHttp() const { return d->http != nullptr; }
quint16 Server::httpPort() const { return d->http ? d->http->port() : 0; }

QUrl Server::httpUrl() const
{
    if (!d->http)
        return {};
    QHostAddress addr = d->http->address();
    if (addr == QHostAddress::Any || addr == QHostAddress::AnyIPv4 || addr == QHostAddress::LocalHost) {
        addr = QHostAddress(QHostAddress::LocalHost);
    } else if (addr == QHostAddress::AnyIPv6) {
        addr = QHostAddress(QHostAddress::LocalHostIPv6);
}
    QUrl url;
    url.setScheme(QStringLiteral("http"));
    url.setHost(addr.toString());
    url.setPort(d->http->port());
    url.setPath(d->http->path());
    return url;
}

void Server::setHttpAuthToken(const QString &token)
{
    d->httpToken = token;
    if (d->http)
        d->http->setAuthToken(token);
}

bool Server::listenLocal(const QString &name)
{
    d->local = std::make_unique<LocalTransport>(d.get());
    if (!d->local->listen(name)) {
        d->local.reset();
        return false;
    }
    return true;
}

bool Server::isListeningLocal() const { return d->local != nullptr; }
QString Server::localServerName() const { return d->local ? d->local->fullServerName() : QString(); }

bool Server::listenFromEnvironment()
{
    bool any = false;
    const QString token = qEnvironmentVariable("QTMCP_TOKEN");

    const QString http = qEnvironmentVariable("QTMCP_HTTP").trimmed();
    if (!http.isEmpty()) {
        QHostAddress host(QHostAddress::LocalHost);
        QString portPart = http;
        const qsizetype colon = http.lastIndexOf(QLatin1Char(':'));
        if (colon >= 0) {
            QString hostPart = http.left(colon);
            if (hostPart.startsWith(QLatin1Char('[')) && hostPart.endsWith(QLatin1Char(']')))
                hostPart = hostPart.mid(1, hostPart.size() - 2);
            if (hostPart == QLatin1StringView("localhost")) {
                host = QHostAddress(QHostAddress::LocalHost);
            } else if (QHostAddress parsed; parsed.setAddress(hostPart)) {
                host = std::move(parsed);
            } else {
                qWarning("QtMcp: invalid host in QTMCP_HTTP: %s (using 127.0.0.1)", qPrintable(hostPart));
}
            portPart = http.mid(colon + 1);
        }
        bool ok = false;
        const uint port = portPart.toUInt(&ok);
        if (!ok || port > 65535) {
            qWarning("QtMcp: invalid port in QTMCP_HTTP: %s", qPrintable(http));
        } else if (listenHttp(host, static_cast<quint16>(port))) {
            if (!token.isEmpty())
                setHttpAuthToken(token);
            any = true;
        }
    }

    const QString local = qEnvironmentVariable("QTMCP_LOCAL").trimmed();
    if (!local.isEmpty() && listenLocal(local))
        any = true;

    return any;
}

void Server::close()
{
    d->http.reset();
    d->local.reset();
    const auto ids = d->sessions.keys();
    for (const QString &id : ids)
        d->endSession(id);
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
    d->tools.insert(definition.name, {definition, std::move(handler)});
    d->scheduleListChanged(QStringLiteral("notifications/tools/list_changed"));
}

bool Server::removeTool(const QString &name)
{
    if (!d->tools.remove(name))
        return false;
    d->scheduleListChanged(QStringLiteral("notifications/tools/list_changed"));
    return true;
}

bool Server::hasTool(const QString &name) const { return d->tools.contains(name); }
QStringList Server::toolNames() const { return d->tools.keys(); }

void Server::addResource(const ResourceDefinition &definition, ResourceReader reader)
{
    Q_ASSERT(!definition.uri.isEmpty());
    d->resources.insert(definition.uri, {definition, std::move(reader)});
    d->scheduleListChanged(QStringLiteral("notifications/resources/list_changed"));
}

bool Server::removeResource(const QString &uri)
{
    if (!d->resources.remove(uri))
        return false;
    d->scheduleListChanged(QStringLiteral("notifications/resources/list_changed"));
    return true;
}

void Server::notifyResourceUpdated(const QString &uri)
{
    const auto all = d->sessions;
    for (const SessionPtr &s : all) {
        if (s->subscriptions.contains(uri)) {
            d->notify(*s, QStringLiteral("notifications/resources/updated"),
                      QJsonObject{{QStringLiteral("uri"), uri}});
}
    }
}

void Server::sendLogMessage(LogLevel level, const QString &logger, const QJsonValue &data)
{
    QJsonObject params{{QStringLiteral("level"), logLevelName(level)}, {QStringLiteral("data"), data}};
    if (!logger.isEmpty())
        params.insert(QStringLiteral("logger"), logger);
    const auto all = d->sessions;
    for (const SessionPtr &s : all) {
        if (!s->protocolVersion.isEmpty() && level >= s->logLevel)
            d->notify(*s, QStringLiteral("notifications/message"), params);
    }
}

int Server::sessionCount() const { return static_cast<int>(d->sessions.size()); }

} // namespace QtMcp
