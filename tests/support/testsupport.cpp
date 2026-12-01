/// @file testsupport.cpp
/// @brief Implementation of the test helpers in testsupport.h.

#ifdef _MSC_VER
#  include <crtdbg.h>
#  include <cstdlib>
#endif

#include "testsupport.h"

#include <QtCore/QAtomicInt>

#include <algorithm>

namespace SondeTest {

void reportCrashesOnStderr()
{
#ifdef _MSC_VER
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    for (const int type : { _CRT_WARN, _CRT_ERROR, _CRT_ASSERT }) {
        _CrtSetReportMode(type, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(type, _CRTDBG_FILE_STDERR);
    }
#endif
}

bool waitUntil(const std::function<bool()> &predicate, int timeoutMs)
{
    QElapsedTimer timer;
    timer.start();
    while (!predicate()) {
        if (timer.hasExpired(timeoutMs))
            return false;
        QEventLoop loop;
        QTimer::singleShot(2, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return true;
}

void spin(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

QString uniqueName(const QString &prefix)
{
    static QAtomicInt counter;
    return QStringLiteral("%1-%2-%3")
            .arg(prefix)
            .arg(QCoreApplication::applicationPid())
            .arg(counter.fetchAndAddRelaxed(1));
}

QString resultText(const QJsonObject &toolResult)
{
    QStringList parts;
    for (const auto &c : toolResult.value(QStringLiteral("content")).toArray()) {
        if (c.toObject().value(QStringLiteral("type")).toString() == QLatin1StringView("text"))
            parts << c.toObject().value(QStringLiteral("text")).toString();
    }
    return parts.join(QLatin1Char('\n'));
}

// ---------------------------------------------------------------------------

LocalClient::LocalClient(const QString &name)
{
    QObject::connect(&m_socket, &QLocalSocket::readyRead, [this] { onReadyRead(); });
    m_socket.connectToServer(name);
    waitUntil([this] { return m_socket.state() == QLocalSocket::ConnectedState; }, 3000);
}

bool LocalClient::isConnected() const
{
    return m_socket.state() == QLocalSocket::ConnectedState;
}

void LocalClient::onReadyRead()
{
    m_buffer += m_socket.readAll();
    qsizetype nl = 0;
    while ((nl = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(nl);
        m_buffer.remove(0, nl + 1);
        const QJsonDocument doc = QJsonDocument::fromJson(line);
        if (doc.isArray()) {
            m_batches << doc.array();
            continue;
        }
        const QJsonObject o = doc.object();
        if (o.contains(QStringLiteral("id")) && !o.contains(QStringLiteral("method"))) {
            m_responses.insert(o.value(QStringLiteral("id")).toInt(-1), o);
        } else {
            m_notifications << o;
        }
    }
}

int LocalClient::sendRequest(const QString &method, const QJsonObject &params)
{
    const int id = m_nextId++;
    QJsonObject msg{ { QStringLiteral("jsonrpc"), QStringLiteral("2.0") },
                     { QStringLiteral("id"), id },
                     { QStringLiteral("method"), method } };
    if (!params.isEmpty())
        msg.insert(QStringLiteral("params"), params);
    sendRaw(QJsonDocument(msg).toJson(QJsonDocument::Compact) + '\n');
    return id;
}

QJsonObject LocalClient::waitForResponse(int id, int timeoutMs)
{
    waitUntil([&] { return m_responses.contains(id); }, timeoutMs);
    return m_responses.take(id);
}

QJsonObject LocalClient::request(const QString &method, const QJsonObject &params, int timeoutMs)
{
    return waitForResponse(sendRequest(method, params), timeoutMs);
}

void LocalClient::notify(const QString &method, const QJsonObject &params)
{
    QJsonObject msg{ { QStringLiteral("jsonrpc"), QStringLiteral("2.0") },
                     { QStringLiteral("method"), method } };
    if (!params.isEmpty())
        msg.insert(QStringLiteral("params"), params);
    sendRaw(QJsonDocument(msg).toJson(QJsonDocument::Compact) + '\n');
}

void LocalClient::sendRaw(const QByteArray &data)
{
    m_socket.write(data);
    m_socket.flush();
}

QJsonObject LocalClient::initialize(const QString &protocolVersion)
{
    const QJsonObject r =
            request(QStringLiteral("initialize"),
                    { { QStringLiteral("protocolVersion"), protocolVersion },
                      { QStringLiteral("capabilities"), QJsonObject() },
                      { QStringLiteral("clientInfo"),
                        QJsonObject{ { QStringLiteral("name"), QStringLiteral("gtest") },
                                     { QStringLiteral("version"), QStringLiteral("1") } } } });
    notify(QStringLiteral("notifications/initialized"));
    return r;
}

QJsonObject LocalClient::callTool(const QString &name, const QJsonObject &arguments, int timeoutMs)
{
    const QJsonObject r = request(
            QStringLiteral("tools/call"),
            { { QStringLiteral("name"), name }, { QStringLiteral("arguments"), arguments } },
            timeoutMs);
    return r.value(QStringLiteral("result")).toObject();
}

QString LocalClient::callToolText(const QString &name, const QJsonObject &arguments, int timeoutMs)
{
    return resultText(callTool(name, arguments, timeoutMs));
}

bool LocalClient::waitForNotification(const QString &method, int timeoutMs, qsizetype from)
{
    return waitUntil(
            [&] {
                for (qsizetype i = from; i < m_notifications.size(); ++i) {
                    if (m_notifications.at(i).value(QStringLiteral("method")).toString() == method)
                        return true;
                }
                return false;
            },
            timeoutMs);
}

// ---------------------------------------------------------------------------

namespace {

/// Tries to parse one complete response from the front of `buf`.
bool parseResponse(QByteArray &buf, HttpResponse *out, bool closed)
{
    const qsizetype headEnd = buf.indexOf("\r\n\r\n");
    if (headEnd < 0)
        return false;
    const QList<QByteArray> lines = buf.left(headEnd).split('\n');
    HttpResponse r;
    r.status = lines.value(0).split(' ').value(1).toInt();
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const qsizetype c = lines.at(i).indexOf(':');
        if (c > 0) {
            r.headers.insert(lines.at(i).left(c).trimmed().toLower(),
                             lines.at(i).mid(c + 1).trimmed());
        }
    }
    const qsizetype bodyStart = headEnd + 4;
    if (r.headers.contains("content-length")) {
        const qsizetype len = r.headers.value("content-length").toLongLong();
        if (buf.size() < bodyStart + len)
            return false;
        r.body = buf.mid(bodyStart, len);
        buf.remove(0, bodyStart + len);
    } else if (r.status == 204 || r.status == 202) {
        buf.remove(0, bodyStart);
    } else {
        if (!closed)
            return false;
        r.body = buf.mid(bodyStart);
        buf.clear();
    }
    *out = std::move(r);
    return true;
}

} // namespace

QList<HttpResponse> rawHttp(quint16 port, const QByteArray &request, int count, int timeoutMs)
{
    QByteArray buf;
    QList<HttpResponse> out;
    bool closed = false;
    // Declared after everything its lambdas touch: it is destroyed first, and its
    // destructor can still emit disconnected().
    QTcpSocket socket;
    QObject::connect(&socket, &QTcpSocket::readyRead, [&] { buf += socket.readAll(); });
    QObject::connect(&socket, &QTcpSocket::disconnected, [&] { closed = true; });
    socket.connectToHost(QStringLiteral("127.0.0.1"), port);
    if (!waitUntil([&] { return socket.state() == QAbstractSocket::ConnectedState; }, timeoutMs))
        return out;
    socket.write(request);
    waitUntil(
            [&] {
                HttpResponse r;
                while (out.size() < count && parseResponse(buf, &r, closed))
                    out << r;
                return out.size() >= count || (closed && buf.isEmpty());
            },
            timeoutMs);
    return out;
}

HttpResponse http(quint16 port, const QByteArray &method, const QByteArray &path,
                  const QList<QPair<QByteArray, QByteArray>> &headers, const QByteArray &body,
                  int timeoutMs)
{
    QByteArray req = method + ' ' + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\n";
    for (const auto &h : headers)
        req += h.first + ": " + h.second + "\r\n";
    if (!body.isEmpty() || method == "POST")
        req += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    req += "Connection: close\r\n\r\n" + body;
    const auto responses = rawHttp(port, req, 1, timeoutMs);
    return responses.isEmpty() ? HttpResponse() : responses.constFirst();
}

QJsonObject HttpClient::initialize()
{
    const QJsonObject msg{
        { QStringLiteral("jsonrpc"), QStringLiteral("2.0") },
        { QStringLiteral("id"), m_nextId++ },
        { QStringLiteral("method"), QStringLiteral("initialize") },
        { QStringLiteral("params"),
          QJsonObject{ { QStringLiteral("protocolVersion"), QStringLiteral("2025-06-18") } } }
    };
    const HttpResponse r = post(msg);
    m_session = r.header("mcp-session-id");
    return r.json();
}

QJsonObject HttpClient::request(const QString &method, const QJsonObject &params)
{
    QJsonObject msg{ { QStringLiteral("jsonrpc"), QStringLiteral("2.0") },
                     { QStringLiteral("id"), m_nextId++ },
                     { QStringLiteral("method"), method } };
    if (!params.isEmpty())
        msg.insert(QStringLiteral("params"), params);
    return post(msg).json();
}

HttpResponse HttpClient::post(const QJsonValue &body,
                              const QList<QPair<QByteArray, QByteArray>> &extraHeaders)
{
    QList<QPair<QByteArray, QByteArray>> headers{
        { "Content-Type", "application/json" }, { "Accept", "application/json, text/event-stream" }
    };
    if (!m_session.isEmpty())
        headers.append({ "Mcp-Session-Id", m_session });
    headers.append(extraHeaders);
    const QByteArray data = body.isArray()
            ? QJsonDocument(body.toArray()).toJson(QJsonDocument::Compact)
            : QJsonDocument(body.toObject()).toJson(QJsonDocument::Compact);
    return http(m_port, "POST", "/mcp", headers, data);
}

SseStream::SseStream(quint16 port, const QByteArray &session)
{
    QObject::connect(&m_socket, &QTcpSocket::readyRead, [this] { onReadyRead(); });
    QObject::connect(&m_socket, &QTcpSocket::connected, [this, session] {
        m_socket.write("GET /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nAccept: "
                       "text/event-stream\r\nMcp-Session-Id: "
                       + session + "\r\n\r\n");
    });
    m_socket.connectToHost(QStringLiteral("127.0.0.1"), port);
}

void SseStream::onReadyRead()
{
    m_buffer += m_socket.readAll();
    if (m_status == 0) {
        const qsizetype end = m_buffer.indexOf("\r\n\r\n");
        if (end < 0)
            return;
        m_status = m_buffer.left(end).split(' ').value(1).toInt();
        m_buffer.remove(0, end + 4);
    }
    qsizetype end = 0;
    while ((end = m_buffer.indexOf("\n\n")) >= 0) {
        const QByteArray block = m_buffer.left(end);
        m_buffer.remove(0, end + 2);
        for (const QByteArray &line : block.split('\n')) {
            if (line.startsWith("data: "))
                m_messages << QJsonDocument::fromJson(line.mid(6)).object();
        }
    }
}

int SseStream::waitForStatus(int timeoutMs)
{
    waitUntil([this] { return m_status != 0 || isClosed(); }, timeoutMs);
    return m_status;
}

bool SseStream::waitForMessage(const QString &method, int timeoutMs)
{
    return waitUntil(
            [&] {
                return std::any_of(
                        m_messages.cbegin(), m_messages.cend(), [&](const QJsonObject &m) {
                            return m.value(QStringLiteral("method")).toString() == method;
                        });
            },
            timeoutMs);
}

} // namespace SondeTest
