/// @file localtransport.cpp
/// @brief Newline-delimited JSON-RPC over QLocalServer.

// Newline-delimited JSON-RPC over QLocalServer (the MCP stdio framing, on a
// local socket). Each connection is one MCP session.

#include "server_p.h"

#include <QtCore/QJsonDocument>
#include <QtNetwork/QLocalServer>
#include <QtNetwork/QLocalSocket>
#include <cstddef>

namespace QtMcp {

/// @brief Longest accepted message line; the connection is dropped beyond it.
static constexpr qsizetype kMaxLineSize = qsizetype{32} * 1024 * 1024;

LocalTransport::LocalTransport(ServerPrivate *server)
    : d(server), m_server(new QLocalServer(this))
{
    
    m_server->setSocketOptions(QLocalServer::UserAccessOption);
    connect(m_server, &QLocalServer::newConnection, this, &LocalTransport::onNewConnection);
}

LocalTransport::~LocalTransport()
{
    const auto sockets = m_server->findChildren<QLocalSocket *>();
    for (QLocalSocket *socket : sockets) {
        socket->disconnect(this);
        const QString id = socket->property("qtmcp_session").toString();
        d->endSession(id);
        socket->abort();
    }
}

bool LocalTransport::listen(const QString &name)
{
    if (name.isEmpty()) {
        qWarning("QtMcp: empty local server name");
        return false;
    }
    // QLocalServer with socket options binds in a private location and
    // renames into place, which would silently replace a live server's
    // socket. Refuse if somebody is answering on that name.
    {
        QLocalSocket probe;
        probe.connectToServer(name);
        if (probe.waitForConnected(200)) {
            qWarning("QtMcp: local server name '%s' is in use by another process", qPrintable(name));
            return false;
        }
    }
    if (m_server->listen(name))
        return true;
    if (m_server->serverError() == QAbstractSocket::AddressInUseError) {
        // A stale socket file from a crashed process.
        QLocalServer::removeServer(name);
        if (m_server->listen(name))
            return true;
    }
    qWarning("QtMcp: cannot listen on local socket '%s': %s", qPrintable(name),
             qPrintable(m_server->errorString()));
    return false;
}

QString LocalTransport::fullServerName() const { return m_server->fullServerName(); }

void LocalTransport::onNewConnection()
{
    while (QLocalSocket *socket = m_server->nextPendingConnection()) {
        const SessionPtr session = d->createSession(QStringLiteral("local"));
        const QString id = session->id;
        socket->setProperty("qtmcp_session", id);

        const QPointer<QLocalSocket> sock(socket);
        const auto send = [sock](const QJsonObject &message) {
            if (sock && sock->state() == QLocalSocket::ConnectedState)
                sock->write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
        };
        session->notify = send;

        const auto buffer = std::make_shared<QByteArray>();
        connect(socket, &QLocalSocket::readyRead, this, [this, socket, sock, id, send, buffer] {
            *buffer += socket->readAll();
            qsizetype start = 0;
            for (;;) {
                const qsizetype nl = buffer->indexOf('\n', start);
                if (nl < 0)
                    break;
                const QByteArray line = buffer->mid(start, nl - start).trimmed();
                start = nl + 1;
                if (line.isEmpty())
                    continue;

                const SessionPtr s = d->sessions.value(id);
                if (!s)
                    return;
                QJsonParseError err;
                const QJsonDocument doc = QJsonDocument::fromJson(line, &err);
                if (err.error != QJsonParseError::NoError) {
                    send(JsonRpc::error(QJsonValue::Null, JsonRpc::ParseError, err.errorString()));
                    continue;
                }
                if (doc.isArray()) {
                    // Legacy (2025-03-26) batches: answer with one array.
                    const QJsonArray batch = doc.array();
                    const auto responses = std::make_shared<QJsonArray>();
                    const auto remaining = std::make_shared<int>(0);
                    for (const auto &v : batch) {
                        if (JsonRpc::expectsResponse(v.toObject()))
                            ++*remaining;
}
                    for (const auto &v : batch) {
                        const QJsonObject m = v.toObject();
                        if (!JsonRpc::expectsResponse(m)) {
                            d->handleMessage(s, m, nullptr);
                            continue;
                        }
                        d->handleMessage(s, m, [sock, responses, remaining](const QJsonObject &r) {
                            responses->append(r);
                            if (--*remaining == 0 && sock)
                                sock->write(QJsonDocument(*responses).toJson(QJsonDocument::Compact) + '\n');
                        });
                    }
                    continue;
                }
                const QJsonObject message = doc.object();
                d->handleMessage(s, message, JsonRpc::expectsResponse(message) ? ReplyFunction(send) : ReplyFunction());
            }
            buffer->remove(0, start);
            if (buffer->size() > kMaxLineSize) {
                qWarning("QtMcp: dropping oversized message on local socket");
                socket->abort();
            }
        });
        connect(socket, &QLocalSocket::disconnected, this, [this, socket, id] {
            d->endSession(id);
            socket->deleteLater();
        });
    }
}

} // namespace QtMcp
