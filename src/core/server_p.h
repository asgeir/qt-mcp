#pragma once

/// @file server_p.h
/// @brief Internal declarations shared by the core implementation files.
///        Not part of the public API.

#include <qtmcp/eventsource.h>
#include <qtmcp/server.h>

#include <QtCore/QElapsedTimer>
#include <QtCore/QHash>
#include <QtCore/QMap>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QSet>
#include <QtCore/QTimer>

#include <deque>
#include <memory>

QT_BEGIN_NAMESPACE
class QLocalServer;
class QLocalSocket;
class QTcpServer;
class QTcpSocket;
QT_END_NAMESPACE

namespace QtMcp {

/// @brief JSON-RPC 2.0 message helpers.
namespace JsonRpc {

/// @brief Standard JSON-RPC error codes.
enum ErrorCode {
    ParseError = -32700,      ///< Invalid JSON.
    InvalidRequest = -32600,  ///< Not a valid request object.
    MethodNotFound = -32601,  ///< Unknown method.
    InvalidParams = -32602,   ///< Invalid method parameters.
    InternalError = -32603,   ///< Internal error.
};
/// @brief A success response.
QJsonObject result(const QJsonValue &id, const QJsonValue &result);
/// @brief An error response (a missing id becomes null).
QJsonObject error(const QJsonValue &id, int code, const QString &message, const QJsonValue &data = {});
/// @brief A notification; params are omitted when empty.
QJsonObject notification(const QString &method, const QJsonObject &params);
/// @brief Whether @p message is a request (has both method and id).
bool isRequest(const QJsonObject &message);
/// @brief Whether @p message must be answered: it has an id and is not itself a response.
bool expectsResponse(const QJsonObject &message);

} // namespace JsonRpc

/// @brief Delivers the response to one request.
using ReplyFunction = std::function<void(const QJsonObject &response)>;
/// @brief Delivers a server-to-client message on a session's stream.
using NotifyFunction = std::function<void(const QJsonObject &message)>;

class ToolCallPrivate;

/// @brief State of one MCP session (one local connection, or one HTTP Mcp-Session-Id).
struct Session
{
    QString id;                        ///< Session id (a UUID).
    QString transport;                 ///< "http" or "local".
    QString protocolVersion;           ///< Negotiated version; empty until initialize.
    QJsonObject clientInfo;            ///< clientInfo from initialize.
    QJsonObject clientCapabilities;    ///< capabilities from initialize.
    bool initialized = false;          ///< Whether notifications/initialized arrived.
    LogLevel logLevel = LogLevel::Info; ///< Minimum level for log notifications.
    QSet<QString> subscriptions;       ///< Subscribed resource URIs.
    NotifyFunction notify;             ///< Stream to the client; empty if none is open.
    QHash<QString, std::weak_ptr<ToolCallPrivate>> activeCalls; ///< In-flight tool calls by request key.
    QElapsedTimer lastActivity;        ///< Time since the last message (for expiry).
};
/// @brief Sessions are shared between the registry and in-flight calls.
using SessionPtr = std::shared_ptr<Session>;

/// @brief Shared state behind ToolCall handles.
class ToolCallPrivate
{
public:
    /// @brief Answers with an error if no handler finished the call.
    ~ToolCallPrivate();

    /// @brief Sends the result (unless cancelled) and releases the call's resources.
    void finish(const ToolResult &result);
    /// @brief Marks the call cancelled, runs cancel handlers, and finishes it silently.
    void cancel();

    QPointer<Server> server;                     ///< Owning server (may be gone).
    std::weak_ptr<Session> session;              ///< Calling session (may be gone).
    QString sessionId;                           ///< Id of the calling session.
    QString toolName;                            ///< Called tool.
    QJsonObject arguments;                       ///< Call arguments.
    QJsonValue requestId;                        ///< JSON-RPC request id.
    QString requestKey;                          ///< requestId serialized, for lookups.
    QJsonValue progressToken;                    ///< _meta.progressToken, if any.
    ReplyFunction reply;                         ///< Delivers the response.
    bool finished = false;                       ///< Whether the call was answered or cancelled.
    bool cancelled = false;                      ///< Whether the call was cancelled.
    QObject *context = nullptr;                  ///< Lifetime object for handlers; see ToolCall::context().
    QList<std::function<void()>> cancelHandlers; ///< Callbacks registered with onCancelled().
};

/// @brief Filter shared by events_read and events_wait.
struct EventFilter
{
    QStringList sources;                  ///< Accepted source names; empty accepts all.
    LogLevel minLevel = LogLevel::Debug;  ///< Minimum severity.
    QString contains;                     ///< Case-insensitive substring of message or category.
    QRegularExpression regex;             ///< Pattern matched against message or category.
    quint64 since = 0;                    ///< Only events with a greater sequence number.

    /// @brief Whether @p event passes the filter.
    bool matches(const Event &event) const;
    /// @brief Parses the common filter arguments of events_read/events_wait.
    /// @return The filter, or std::nullopt with @p error set.
    static std::optional<EventFilter> fromArguments(const QJsonObject &args, QString *error);
};

class HttpTransport;
class LocalTransport;

/// @brief Implementation of Server: registries, sessions, dispatch and events.
class ServerPrivate
{
public:
    /// @brief Sets defaults from the application and wires the coalescing timers.
    explicit ServerPrivate(Server *q);
    /// @brief Destroys the implementation.
    ~ServerPrivate();

    Server *q;             ///< Public object.
    QString name;          ///< serverInfo name.
    QString version;       ///< serverInfo version.
    QString instructions;  ///< initialize instructions.

    /// @brief A registered tool.
    struct ToolEntry
    {
        ToolDefinition definition; ///< Advertised definition.
        AsyncToolHandler handler;  ///< Handler (synchronous tools are wrapped).
    };
    /// @brief A registered resource.
    struct ResourceEntry
    {
        ResourceDefinition definition; ///< Advertised definition.
        ResourceReader reader;         ///< Produces the contents.
    };
    QMap<QString, ToolEntry> tools;          ///< Tools by name.
    QMap<QString, ResourceEntry> resources;  ///< Resources by URI.

    QHash<QString, SessionPtr> sessions;     ///< Live sessions by id.
    std::unique_ptr<HttpTransport> http;     ///< HTTP transport, if listening.
    QString httpToken;                       ///< Bearer token for HTTP.
    std::unique_ptr<LocalTransport> local;   ///< Local socket transport, if listening.

    // --- sessions & dispatch

    /// @brief Creates and registers a session for @p transport.
    SessionPtr createSession(const QString &transport);
    /// @brief Ends a session: cancels its calls, closes its stream, emits sessionEnded.
    void endSession(const QString &id);
    /// @brief Dispatches one JSON-RPC message.
    /// @param session The sending session.
    /// @param message The message.
    /// @param reply Receives the response; required exactly when JsonRpc::expectsResponse().
    void handleMessage(const SessionPtr &session, const QJsonObject &message, const ReplyFunction &reply);
    /// @brief Sends a notification on a session's stream (dropped if it has none).
    void notify(Session &session, const QString &method, const QJsonObject &params);
    /// @brief Sends a notification to every initialized session.
    void broadcast(const QString &method, const QJsonObject &params);
    /// @brief Queues a list_changed notification, coalescing bursts of changes.
    void scheduleListChanged(const QString &method);
    QSet<QString> pendingListChanged;  ///< list_changed methods waiting to be sent.
    QTimer listChangedTimer;           ///< Flushes pendingListChanged.

    /// @brief Handles a notification (initialized, cancelled; others are ignored).
    void handleNotification(Session &session, const QString &method, const QJsonObject &params);
    /// @brief Handles a request answered at once (everything but tools/call). @return The full response.
    QJsonObject handleRequest(Session &session, const QString &method, const QJsonValue &id, const QJsonObject &params);
    /// @brief Handles initialize: negotiates the version and records the client.
    QJsonObject handleInitialize(Session &session, const QJsonObject &params);
    /// @brief Handles tools/call: validates arguments and starts the handler.
    void handleToolsCall(const SessionPtr &session, const QJsonValue &id, const QJsonObject &params, const ReplyFunction &reply) const;
    /// @brief Handles resources/read and returns the full response.
    QJsonObject handleResourcesRead(const QJsonValue &id, const QJsonObject &params) const;

    // --- events (events.cpp)

    /// @brief A pending events_wait call.
    struct Waiter
    {
        EventFilter filter; ///< What to wait for.
        ToolCall call;      ///< The call to answer.
        int limit = 50;     ///< Maximum events to return.
    };
    QList<QPointer<EventSource>> sources;     ///< Added event sources.
    std::deque<Event> events;                 ///< Ring buffer, oldest first.
    int eventCapacity = 5000;                 ///< Maximum buffered events.
    quint64 nextSequence = 1;                 ///< Sequence number of the next event.
    quint64 droppedEvents = 0;                ///< Events evicted from the buffer.
    QList<std::shared_ptr<Waiter>> waiters;   ///< Pending events_wait calls.
    QSet<QString> dirtyEventResources;        ///< events:// URIs with unsent updates.
    QTimer eventResourceTimer;                ///< Throttles resource-updated notifications.

    /// @brief Buffers an event, notifies clients and resolves matching waiters.
    void recordEvent(const Event &incoming);
    /// @brief (Re)registers events_read/events_wait with the current source list.
    void registerEventTools();
    /// @brief The events_read tool.
    ToolResult eventsRead(const QJsonObject &args) const;
    /// @brief The events_wait tool: answers from the buffer, or registers a Waiter with a timeout.
    void eventsWait(const ToolCall &call);
    /// @brief Matching events from the buffer.
    /// @param filter The filter.
    /// @param limit Maximum number of events.
    /// @param newest Take the newest matches (otherwise the oldest after filter.since).
    /// @return The events, oldest first.
    QList<Event> queryEvents(const EventFilter &filter, int limit, bool newest) const;
    /// @brief One Event::toLine() per line.
    static QString formatEvents(const QList<Event> &list);
    /// @brief Sequence number of the newest event so far (0 if none).
    quint64 lastSequence() const { return nextSequence - 1; }
};

/// @brief MCP Streamable HTTP transport on a QTcpServer (httptransport.cpp).
class HttpTransport : public QObject
{
public:
    /// @brief Creates the transport for @p server (not listening yet).
    explicit HttpTransport(ServerPrivate *server);
    /// @brief Closes all connections; sessions lose their streams.
    ~HttpTransport() override;

    /// @brief Starts listening. @return Whether it succeeded.
    bool listen(const QHostAddress &address, quint16 port, const QString &path);
    /// @brief The bound port.
    quint16 port() const;
    /// @brief The bound address.
    QHostAddress address() const;
    /// @brief The endpoint path.
    QString path() const { return m_path; }
    /// @brief Sets the required bearer token (empty disables auth).
    void setAuthToken(const QString &token) { m_token = token; }
    /// @brief Closes the SSE stream of an ended session.
    void sessionEnded(const QString &id);

private:
    struct Request;
    struct Connection;
    /// @brief Result of trying to parse a request from the front of a buffer.
    enum class ParseStatus {
        Incomplete, ///< More data is needed.
        Complete,   ///< A request was parsed and removed from the buffer.
        Error,      ///< The data is malformed or too large; respond with the given status and close.
    };
    /// @brief Parses one request from the front of @p buffer (and removes it when complete).
    /// @param buffer Received bytes.
    /// @param request Receives the request.
    /// @param errorStatus Receives the HTTP status to respond with on Error.
    static ParseStatus parseRequest(QByteArray *buffer, Request *request, int *errorStatus);
    /// @brief Parses the request line and headers. @return False if the request line is malformed.
    static bool parseHead(const QByteArray &head, Request *request);
    /// @brief Reads the body that starts at @p bodyStart (Content-Length or chunked).
    /// @param consumed Receives the number of bytes from the start of @p buffer that the request used.
    static ParseStatus readBody(const QByteArray &buffer, qsizetype bodyStart, Request *request,
                                qsizetype *consumed, int *errorStatus);
    /// @brief Accepts pending connections.
    void onNewConnection();
    /// @brief Parses buffered requests on @p socket and dispatches complete ones.
    void onReadyRead(QTcpSocket *socket);
    /// @brief Applies origin/auth/path checks and routes by method.
    void handleRequest(QTcpSocket *socket, const Request &request);
    /// @brief Handles POST: JSON-RPC messages, answered when all requests complete.
    void handlePost(QTcpSocket *socket, const Request &request);
    /// @brief The messages in a POST body (@p batch set if it was an array), or std::nullopt after writing an error.
    std::optional<QList<QJsonObject>> parseMessages(QTcpSocket *socket, const Request &request, bool *batch);
    /// @brief The session a POST belongs to (a new one for initialize), or nullptr after writing an error.
    SessionPtr sessionFor(QTcpSocket *socket, const Request &request, const QList<QJsonObject> &messages, bool *isInitialize);
    /// @brief Dispatches the messages of a POST and writes the response once every request is answered.
    void dispatchPost(QTcpSocket *socket, const Request &request, const SessionPtr &session,
                      const QList<QJsonObject> &messages, bool batch, bool isInitialize);
    /// @brief Writes the response to a POST whose requests are all answered, then resumes reading.
    void finishPost(QTcpSocket *socket, const Request &request, const QByteArray &body,
                    const QList<QPair<QByteArray, QByteArray>> &headers);
    /// @brief Handles GET: opens the session's server-sent-events stream.
    void handleGet(QTcpSocket *socket, const Request &request);
    /// @brief Writes a complete HTTP response (with CORS headers for allowed origins).
    void writeResponse(QTcpSocket *socket, int status, const QByteArray &body,
                       const QByteArray &contentType, const QList<QPair<QByteArray, QByteArray>> &headers,
                       const Request &request);
    /// @brief Writes a JSON-RPC error object as the response body.
    void writeJsonRpcError(QTcpSocket *socket, int status, int code, const QString &message, const Request &request);
    /// @brief Whether a browser Origin is acceptable (localhost only, against DNS rebinding).
    bool originAllowed(const QByteArray &origin) const;
    /// @brief Ends HTTP sessions that have been idle too long.
    void expireSessions();

    ServerPrivate *d;                                                ///< Server implementation.
    QTcpServer *m_server = nullptr;                                  ///< Listening socket.
    QString m_path;                                                  ///< Endpoint path.
    QString m_token;                                                 ///< Required bearer token.
    QHash<QTcpSocket *, std::shared_ptr<Connection>> m_connections;  ///< Per-connection parser state.
    QHash<QString, QPointer<QTcpSocket>> m_streams;                  ///< SSE socket per session id.
    QTimer m_pingTimer;                                              ///< Keeps SSE streams alive.
    QTimer m_expiryTimer;                                            ///< Runs expireSessions().
};

/// @brief Newline-delimited JSON-RPC over a QLocalServer (localtransport.cpp).
class LocalTransport : public QObject
{
public:
    /// @brief Creates the transport for @p server (not listening yet).
    explicit LocalTransport(ServerPrivate *server);
    /// @brief Ends all local sessions and closes their sockets.
    ~LocalTransport() override;

    /// @brief Starts listening on @p name. @return Whether it succeeded.
    bool listen(const QString &name);
    /// @brief The full socket path or pipe name.
    QString fullServerName() const;
    /// @brief The name passed to listen().
    QString serverName() const;

private:
    struct Connection;
    /// @brief Accepts connections; each becomes a session.
    void onNewConnection();
    /// @brief Splits buffered data on @p conn into lines and handles each.
    void onReadyRead(const std::shared_ptr<Connection> &conn);
    /// @brief Handles one line: a JSON-RPC message or a legacy batch.
    void handleLine(const std::shared_ptr<Connection> &conn, const QByteArray &line);
    /// @brief Handles a legacy (2025-03-26) batch, answering with one array line.
    void handleBatch(const std::shared_ptr<Connection> &conn, const SessionPtr &session, const QJsonArray &batch);

    ServerPrivate *d;                  ///< Server implementation.
    QLocalServer *m_server = nullptr;  ///< Listening socket.
};

} // namespace QtMcp
