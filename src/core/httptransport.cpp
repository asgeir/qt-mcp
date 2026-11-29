/// @file httptransport.cpp
/// @brief MCP Streamable HTTP transport on a bare QTcpServer.

// MCP "Streamable HTTP" transport on top of a bare QTcpServer.
//
// Implements just enough HTTP/1.1 for MCP clients: keep-alive, Content-Length
// and chunked request bodies, JSON responses to POST, a server-sent-events
// stream on GET for server -> client notifications, and DELETE to end a
// session.

#include "server_p.h"

#include <QtCore/QJsonDocument>
#include <QtCore/QUrl>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <cstddef>

namespace QtMcp {

/// @brief Largest accepted request head (431 beyond).
static constexpr qsizetype kMaxHeaderSize = qsizetype{64} * 1024;
/// @brief Largest accepted request body (413 beyond).
static constexpr qsizetype kMaxBodySize = qsizetype{32} * 1024 * 1024;
/// @brief Idle time after which an HTTP session without a stream expires.
static constexpr int kSessionIdleTimeoutMs = 30 * 60 * 1000;

/// @brief A parsed HTTP request.
struct HttpTransport::Request
{
    QByteArray method; ///< Upper-cased method, e.g. "POST".
    QByteArray target; ///< Request target including any query string.
    QByteArray path; ///< Target without the query string.
    QByteArray version; ///< HTTP version, e.g. "HTTP/1.1".
    QHash<QByteArray, QByteArray> headers; ///< Header fields; names lower-cased.
    QByteArray body; ///< Decoded body.
    bool keepAlive = true; ///< Whether the connection stays open after the response.

    /// @brief A header value by lower-case name (empty if absent).
    QByteArray header(const char *name) const { return headers.value(QByteArray(name)); }
};

/// @brief Per-connection parser state.
struct HttpTransport::Connection
{
    QByteArray buffer; ///< Received bytes not yet parsed.
    bool busy = false; ///< Waiting for an asynchronous reply; further requests wait.
    bool streaming = false; ///< Turned into an SSE stream; input is ignored.
};

/// @brief The reason phrase of an HTTP status code.
static QByteArray reasonPhrase(int status)
{
    switch (status) {
    case 200: return "OK";
    case 202: return "Accepted";
    case 204: return "No Content";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 413: return "Payload Too Large";
    case 431: return "Request Header Fields Too Large";
    case 500: return "Internal Server Error";
    default: return "Unknown";
    }
}

/// @brief Decodes a chunked request body.
///
/// Decodes a chunked body starting at `from`. Returns the number of bytes
/// consumed (from `from`), 0 if more data is needed, -1 on a malformed body.
static qsizetype decodeChunked(const QByteArray &buf, qsizetype from, QByteArray *out)
{
    qsizetype pos = from;
    out->clear();
    for (;;) {
        const qsizetype lineEnd = buf.indexOf("\r\n", pos);
        if (lineEnd < 0)
            return 0;
        QByteArray sizeLine = buf.mid(pos, lineEnd - pos);
        const qsizetype semi = sizeLine.indexOf(';');
        if (semi >= 0)
            sizeLine.truncate(semi);
        bool ok = false;
        const qint64 size = sizeLine.trimmed().toLongLong(&ok, 16);
        // Compare without adding: size can be up to LLONG_MAX, and out->size() + size could overflow.
        if (!ok || size < 0 || size > kMaxBodySize - out->size())
            return -1;
        pos = lineEnd + 2;
        if (size == 0) {
            // Skip optional trailers up to the terminating blank line.
            const qsizetype end = buf.indexOf("\r\n", pos);
            if (end < 0)
                return 0;
            if (end == pos)
                return end + 2 - from;
            const qsizetype trailersEnd = buf.indexOf("\r\n\r\n", pos);
            if (trailersEnd < 0)
                return 0;
            return trailersEnd + 4 - from;
        }
        if (buf.size() < pos + size + 2)
            return 0;
        out->append(buf.constData() + pos, size);
        pos += size + 2;
    }
}

HttpTransport::HttpTransport(ServerPrivate *server)
    : d(server), m_server(new QTcpServer(this))
{
    
    connect(m_server, &QTcpServer::pendingConnectionAvailable, this, &HttpTransport::onNewConnection);

    m_pingTimer.setInterval(15000);
    connect(&m_pingTimer, &QTimer::timeout, this, [this] {
        for (const auto &s : std::as_const(m_streams)) {
            if (s)
                s->write(": ping\n\n");
        }
    });
    m_pingTimer.start();

    m_expiryTimer.setInterval(60000);
    connect(&m_expiryTimer, &QTimer::timeout, this, &HttpTransport::expireSessions);
    m_expiryTimer.start();
}

HttpTransport::~HttpTransport()
{
    // Sessions carried by this transport cannot be reached any more.
    const auto sessions = d->sessions;
    for (const SessionPtr &s : sessions) {
        if (s->transport == QLatin1StringView("http"))
            s->notify = nullptr;
    }
    const auto sockets = m_connections.keys();
    for (QTcpSocket *socket : sockets) {
        socket->disconnect(this);
        socket->abort();
        delete socket;
    }
    m_connections.clear();
}

bool HttpTransport::listen(const QHostAddress &address, quint16 port, const QString &path)
{
    m_path = path.startsWith(QLatin1Char('/')) ? path : QLatin1Char('/') + path;
    if (!m_server->listen(address, port)) {
        qWarning("QtMcp: cannot listen on %s:%u: %s", qPrintable(address.toString()), port,
                 qPrintable(m_server->errorString()));
        return false;
    }
    return true;
}

quint16 HttpTransport::port() const { return m_server->serverPort(); }
QHostAddress HttpTransport::address() const { return m_server->serverAddress(); }

void HttpTransport::sessionEnded(const QString &id)
{
    if (const QPointer<QTcpSocket> s = m_streams.take(id))
        s->disconnectFromHost();
}

void HttpTransport::onNewConnection()
{
    while (QTcpSocket *socket = m_server->nextPendingConnection()) {
        m_connections.insert(socket, std::make_shared<Connection>());
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] { onReadyRead(socket); });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
            const auto conn = m_connections.take(socket);
            if (conn && conn->streaming) {
                for (auto it = m_streams.begin(); it != m_streams.end();) {
                    if (it.value() == socket || !it.value()) {
                        if (const SessionPtr s = d->sessions.value(it.key()))
                            s->notify = nullptr;
                        it = m_streams.erase(it);
                    } else {
                        ++it;
                    }
                }
            }
            socket->deleteLater();
        });
    }
}

bool HttpTransport::parseHead(const QByteArray &head, Request *req)
{
    const QList<QByteArray> lines = head.split('\n');
    const QList<QByteArray> requestLine = lines.value(0).trimmed().split(' ');
    if (requestLine.size() != 3)
        return false;
    req->method = requestLine.at(0).toUpper();
    req->target = requestLine.at(1);
    req->version = requestLine.at(2);
    const qsizetype q = req->target.indexOf('?');
    req->path = q >= 0 ? req->target.left(q) : req->target;
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const QByteArray &line = lines.at(i);
        const qsizetype colon = line.indexOf(':');
        if (colon > 0)
            req->headers.insert(line.left(colon).trimmed().toLower(), line.mid(colon + 1).trimmed());
    }
    const QByteArray connection = req->header("connection").toLower();
    req->keepAlive = req->version == "HTTP/1.0" ? connection.contains("keep-alive") : !connection.contains("close");
    return true;
}

HttpTransport::ParseStatus HttpTransport::readBody(const QByteArray &buffer, qsizetype bodyStart, Request *req,
                                                   qsizetype *consumed, int *errorStatus)
{
    if (req->header("transfer-encoding").toLower().contains("chunked")) {
        const qsizetype n = decodeChunked(buffer, bodyStart, &req->body);
        if (n < 0) {
            *errorStatus = 400;
            return ParseStatus::Error;
        }
        *consumed = bodyStart + n;
        return n == 0 ? ParseStatus::Incomplete : ParseStatus::Complete;
    }
    bool ok = true;
    const QByteArray cl = req->header("content-length");
    const qint64 length = cl.isEmpty() ? 0 : cl.toLongLong(&ok);
    if (!ok || length < 0 || length > kMaxBodySize) {
        *errorStatus = 413;
        return ParseStatus::Error;
    }
    if (buffer.size() < bodyStart + length)
        return ParseStatus::Incomplete;
    req->body = buffer.mid(bodyStart, length);
    *consumed = bodyStart + length;
    return ParseStatus::Complete;
}

HttpTransport::ParseStatus HttpTransport::parseRequest(QByteArray *buffer, Request *req, int *errorStatus)
{
    const qsizetype headerEnd = buffer->indexOf("\r\n\r\n");
    if (headerEnd < 0) {
        *errorStatus = 431;
        return buffer->size() > kMaxHeaderSize ? ParseStatus::Error : ParseStatus::Incomplete;
    }
    if (!parseHead(buffer->left(headerEnd), req)) {
        *errorStatus = 400;
        return ParseStatus::Error;
    }
    qsizetype consumed = 0;
    const ParseStatus status = readBody(*buffer, headerEnd + 4, req, &consumed, errorStatus);
    if (status == ParseStatus::Complete)
        buffer->remove(0, consumed);
    return status;
}

void HttpTransport::onReadyRead(QTcpSocket *socket)
{
    const auto conn = m_connections.value(socket);
    if (!conn)
        return;
    conn->buffer += socket->readAll();

    // One request at a time: a busy connection waits for its asynchronous reply,
    // and a streaming one no longer takes requests.
    while (!conn->busy && !conn->streaming && m_connections.contains(socket)) {
        Request req;
        int errorStatus = 0;
        const ParseStatus status = parseRequest(&conn->buffer, &req, &errorStatus);
        if (status == ParseStatus::Incomplete)
            return;
        if (status == ParseStatus::Error) {
            req.keepAlive = false;
            writeResponse(socket, errorStatus, {}, {}, {}, req);
            conn->buffer.clear();
            return;
        }
        handleRequest(socket, req);
    }
}

bool HttpTransport::originAllowed(const QByteArray &origin) const
{
    // Protects against DNS rebinding: browsers always send Origin, other
    // clients usually don't.
    if (origin.isEmpty() || origin == "null")
        return origin.isEmpty();
    const QString host = QUrl(QString::fromLatin1(origin)).host();
    return host == QLatin1StringView("localhost") || host == QLatin1StringView("127.0.0.1")
        || host == QLatin1StringView("::1") || host.endsWith(QLatin1StringView(".localhost"));
}

void HttpTransport::handleRequest(QTcpSocket *socket, const Request &req)
{
    if (!originAllowed(req.header("origin"))) {
        writeResponse(socket, 403, "Forbidden origin", "text/plain", {}, req);
        return;
    }

    if (req.method == "OPTIONS") {
        writeResponse(socket, 204, {}, {}, {}, req);
        return;
    }

    if (req.path != m_path.toUtf8()) {
        writeResponse(socket, 404, "Not found", "text/plain", {}, req);
        return;
    }

    if (!m_token.isEmpty() && req.header("authorization") != "Bearer " + m_token.toUtf8()) {
        writeResponse(socket, 401, "Unauthorized", "text/plain",
                      {{"WWW-Authenticate", "Bearer"}}, req);
        return;
    }

    if (req.method == "POST") {
        handlePost(socket, req);
    } else if (req.method == "GET") {
        handleGet(socket, req);
    } else if (req.method == "DELETE") {
        const QString id = QString::fromLatin1(req.header("mcp-session-id"));
        if (!d->sessions.contains(id)) {
            writeResponse(socket, 404, "Session not found", "text/plain", {}, req);
            return;
        }
        d->endSession(id);
        writeResponse(socket, 200, {}, {}, {}, req);
    } else {
        writeResponse(socket, 405, {}, {}, {{"Allow", "GET, POST, DELETE, OPTIONS"}}, req);
    }
}

void HttpTransport::handlePost(QTcpSocket *socket, const Request &req)
{
    bool batch = false;
    const auto messages = parseMessages(socket, req, &batch);
    if (!messages)
        return;
    bool isInitialize = false;
    const SessionPtr session = sessionFor(socket, req, *messages, &isInitialize);
    if (!session)
        return;
    dispatchPost(socket, req, session, *messages, batch, isInitialize);
}

std::optional<QList<QJsonObject>> HttpTransport::parseMessages(QTcpSocket *socket, const Request &req, bool *batch)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(req.body, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        writeJsonRpcError(socket, 400, JsonRpc::ParseError, parseError.errorString(), req);
        return std::nullopt;
    }
    QList<QJsonObject> messages;
    *batch = doc.isArray();
    if (doc.isObject())
        messages << doc.object();
    for (const auto &v : doc.array()) {
        if (!v.isObject()) {
            writeJsonRpcError(socket, 400, JsonRpc::InvalidRequest, QStringLiteral("Batch entries must be objects"), req);
            return std::nullopt;
        }
        messages << v.toObject();
    }
    if (messages.isEmpty()) {
        writeJsonRpcError(socket, 400, JsonRpc::InvalidRequest, QStringLiteral("Empty request"), req);
        return std::nullopt;
    }
    return messages;
}

SessionPtr HttpTransport::sessionFor(QTcpSocket *socket, const Request &req, const QList<QJsonObject> &messages,
                                     bool *isInitialize)
{
    *isInitialize = std::any_of(messages.cbegin(), messages.cend(), [](const QJsonObject &m) {
        return m.value(QStringLiteral("method")).toString() == QLatin1StringView("initialize");
    });
    if (*isInitialize) {
        if (messages.size() == 1)
            return d->createSession(QStringLiteral("http"));
        writeJsonRpcError(socket, 400, JsonRpc::InvalidRequest, QStringLiteral("initialize must not be part of a batch"), req);
        return nullptr;
    }
    const QString id = QString::fromLatin1(req.header("mcp-session-id"));
    if (id.isEmpty()) {
        writeJsonRpcError(socket, 400, JsonRpc::InvalidRequest, QStringLiteral("Missing Mcp-Session-Id header"), req);
        return nullptr;
    }
    SessionPtr session = d->sessions.value(id);
    if (!session || session->transport != QLatin1StringView("http")) {
        writeJsonRpcError(socket, 404, JsonRpc::InvalidRequest, QStringLiteral("Session not found"), req);
        return nullptr;
    }
    return session;
}

namespace {

/// @brief The body answering a POST: the single response, or an array of the batch's responses.
QByteArray postBody(const QList<QJsonObject> &responses, bool batch)
{
    if (!batch)
        return QJsonDocument(responses.constFirst()).toJson(QJsonDocument::Compact);
    QJsonArray array;
    for (const QJsonObject &r : responses) {
        if (!r.isEmpty()) // notifications have no response
            array.append(r);
    }
    return QJsonDocument(array).toJson(QJsonDocument::Compact);
}

} // namespace

void HttpTransport::finishPost(QTcpSocket *socket, const Request &req, const QByteArray &body,
                               const QList<QPair<QByteArray, QByteArray>> &headers)
{
    if (const auto c = m_connections.value(socket))
        c->busy = false;
    writeResponse(socket, 200, body, "application/json", headers, req);
    // Continue with any pipelined request that arrived meanwhile.
    QMetaObject::invokeMethod(this, [self = QPointer<HttpTransport>(this), sock = QPointer<QTcpSocket>(socket)] {
        if (self && sock)
            self->onReadyRead(sock);
    }, Qt::QueuedConnection);
}

void HttpTransport::dispatchPost(QTcpSocket *socket, const Request &req, const SessionPtr &session,
                                 const QList<QJsonObject> &messages, bool batch, bool isInitialize)
{
    const qsizetype requestCount = std::count_if(messages.cbegin(), messages.cend(), JsonRpc::expectsResponse);
    if (requestCount == 0) {
        for (const QJsonObject &m : messages)
            d->handleMessage(session, m, nullptr);
        writeResponse(socket, 202, {}, {}, {}, req);
        return;
    }

    // The connection is busy (later pipelined requests wait) until every request is answered.
    struct Pending
    {
        QList<QJsonObject> responses; ///< Responses by message index (empty for notifications).
        qsizetype remaining = 0;      ///< Requests not yet answered.
    };
    const auto pending = std::make_shared<Pending>();
    pending->responses.resize(messages.size());
    pending->remaining = requestCount;
    m_connections.value(socket)->busy = true;

    QList<QPair<QByteArray, QByteArray>> headers;
    if (isInitialize)
        headers.append({"Mcp-Session-Id", session->id.toLatin1()});

    const QPointer<HttpTransport> self(this);
    const QPointer<QTcpSocket> sock(socket);
    const auto complete = [self, sock, pending, batch, headers, req] {
        if (self && sock)
            self->finishPost(sock, req, postBody(pending->responses, batch), headers);
    };

    for (qsizetype i = 0; i < messages.size(); ++i) {
        if (!JsonRpc::expectsResponse(messages.at(i))) {
            d->handleMessage(session, messages.at(i), nullptr);
            continue;
        }
        d->handleMessage(session, messages.at(i), [pending, i, complete](const QJsonObject &response) {
            pending->responses.replace(i, response);
            if (--pending->remaining == 0)
                complete();
        });
    }
}

void HttpTransport::handleGet(QTcpSocket *socket, const Request &req)
{
    if (!req.header("accept").contains("text/event-stream")) {
        writeResponse(socket, 405, {}, {}, {{"Allow", "POST, DELETE, OPTIONS"}}, req);
        return;
    }
    const QString id = QString::fromLatin1(req.header("mcp-session-id"));
    if (id.isEmpty()) {
        writeResponse(socket, 400, "Missing Mcp-Session-Id header", "text/plain", {}, req);
        return;
    }
    const SessionPtr session = d->sessions.value(id);
    if (!session || session->transport != QLatin1StringView("http")) {
        writeResponse(socket, 404, "Session not found", "text/plain", {}, req);
        return;
    }

    // One stream per session; a new GET replaces the old one.
    if (const QPointer<QTcpSocket> old = m_streams.take(id); old && old != socket)
        old->disconnectFromHost();

    QByteArray head = "HTTP/1.1 200 OK\r\n"
                      "Content-Type: text/event-stream\r\n"
                      "Cache-Control: no-cache\r\n"
                      "Connection: keep-alive\r\n";
    const QByteArray origin = req.header("origin");
    if (!origin.isEmpty())
        head += "Access-Control-Allow-Origin: " + origin + "\r\n";
    head += "\r\n: stream open\n\n";
    socket->write(head);

    m_connections.value(socket)->streaming = true;
    m_streams.insert(id, socket);
    const QPointer<QTcpSocket> sock(socket);
    session->notify = [sock](const QJsonObject &message) {
        if (sock)
            sock->write("event: message\ndata: " + QJsonDocument(message).toJson(QJsonDocument::Compact) + "\n\n");
    };
}

void HttpTransport::writeResponse(QTcpSocket *socket, int status, const QByteArray &body,
                                  const QByteArray &contentType,
                                  const QList<QPair<QByteArray, QByteArray>> &headers,
                                  const Request &request)
{
    QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reasonPhrase(status) + "\r\n";
    if (!contentType.isEmpty())
        out += "Content-Type: " + contentType + "\r\n";
    if (status != 204)
        out += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    for (const auto &h : headers)
        out += h.first + ": " + h.second + "\r\n";

    const QByteArray origin = request.header("origin");
    if (!origin.isEmpty() && originAllowed(origin)) {
        out += "Access-Control-Allow-Origin: " + origin + "\r\n"
               "Access-Control-Expose-Headers: Mcp-Session-Id\r\n"
               "Vary: Origin\r\n";
        if (request.method == "OPTIONS") {
            out += "Access-Control-Allow-Methods: GET, POST, DELETE, OPTIONS\r\n"
                   "Access-Control-Allow-Headers: Content-Type, Accept, Authorization, "
                   "Mcp-Session-Id, Mcp-Protocol-Version, Last-Event-ID\r\n"
                   "Access-Control-Max-Age: 86400\r\n";
        }
    }
    out += request.keepAlive ? "Connection: keep-alive\r\n" : "Connection: close\r\n";
    out += "\r\n";
    out += body;
    socket->write(out);
    if (!request.keepAlive)
        socket->disconnectFromHost();
}

void HttpTransport::writeJsonRpcError(QTcpSocket *socket, int status, int code, const QString &message,
                                      const Request &request)
{
    const QByteArray body = QJsonDocument(JsonRpc::error(QJsonValue::Null, code, message))
                                .toJson(QJsonDocument::Compact);
    writeResponse(socket, status, body, "application/json", {}, request);
}

void HttpTransport::expireSessions()
{
    const auto sessions = d->sessions;
    for (const SessionPtr &s : sessions) {
        if (s->transport != QLatin1StringView("http") || m_streams.value(s->id)
            || !s->activeCalls.isEmpty())
            continue;
        if (s->lastActivity.hasExpired(kSessionIdleTimeoutMs))
            d->endSession(s->id);
    }
}

} // namespace QtMcp
