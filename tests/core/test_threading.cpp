// WorkerThread mode: the transports and sessions on a worker thread (design 0015, phase 3).

#include <qtmcp/server.h>

#include "testsupport.h"

#include <QtCore/QJsonDocument>
#include <QtCore/QThread>
#include <QtNetwork/QLocalSocket>

#include <gtest/gtest.h>

#include <atomic>
#include <thread>

using namespace QtMcp;
using namespace QtMcpTest;

namespace {

/// @brief A blocking local-socket client for use on a thread of its own, so it
///        keeps working while the main thread is blocked.
class ThreadClient
{
public:
    /// @brief Connects to @p name (call on the thread that uses the client).
    explicit ThreadClient(const QString &name)
    {
        m_socket.connectToServer(name);
        m_socket.waitForConnected(3000);
    }

    /// @brief Sends a request and waits up to @p timeoutMs for its response.
    QJsonObject request(int id, const QString &method, const QJsonObject &params = { },
                        int timeoutMs = 3000)
    {
        const QJsonObject message{ { QStringLiteral("jsonrpc"), QStringLiteral("2.0") },
                                   { QStringLiteral("id"), id },
                                   { QStringLiteral("method"), method },
                                   { QStringLiteral("params"), params } };
        m_socket.write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
        m_socket.waitForBytesWritten(1000);
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < timeoutMs) {
            while (m_socket.canReadLine()) {
                const QJsonObject r = QJsonDocument::fromJson(m_socket.readLine()).object();
                if (r.value(QStringLiteral("id")).toInt() == id)
                    return r;
            }
            m_socket.waitForReadyRead(50);
        }
        return { };
    }

private:
    QLocalSocket m_socket; ///< Connection to the server.
};

/// @brief initialize params.
QJsonObject initializeParams()
{
    return { { QStringLiteral("protocolVersion"), QStringLiteral("2025-06-18") },
             { QStringLiteral("capabilities"), QJsonObject() },
             { QStringLiteral("clientInfo"),
               QJsonObject{ { QStringLiteral("name"), QStringLiteral("t") },
                            { QStringLiteral("version"), QStringLiteral("1") } } } };
}

} // namespace

TEST(Threading, ModeIsChosenBeforeListening)
{
    Server s;
    ASSERT_TRUE(s.setThreading(ServerThreading::WorkerThread));
    EXPECT_EQ(s.threading(), ServerThreading::WorkerThread);
    ASSERT_TRUE(s.listenLocal(uniqueName(QStringLiteral("mode"))));
    EXPECT_FALSE(s.setThreading(ServerThreading::GuiThread)); // too late
    EXPECT_EQ(s.threading(), ServerThreading::WorkerThread);
    EXPECT_TRUE(s.isListeningLocal());
    EXPECT_FALSE(s.localServerName().isEmpty());
}

TEST(Threading, TheProtocolAnswersWhileTheMainThreadIsBlocked)
{
    Server s;
    s.setThreading(ServerThreading::WorkerThread);
    const QString name = uniqueName(QStringLiteral("blocked"));
    ASSERT_TRUE(s.listenLocal(name));

    std::atomic<bool> answered = false;
    std::atomic<qint64> pingMs = -1;
    std::thread client([&] {
        ThreadClient c(name);
        if (c.request(1, QStringLiteral("initialize"), initializeParams())
                    .contains(QStringLiteral("result"))) {
            QElapsedTimer t;
            t.start();
            const bool ping =
                    c.request(2, QStringLiteral("ping")).contains(QStringLiteral("result"));
            pingMs = t.elapsed();
            const bool list =
                    c.request(3, QStringLiteral("tools/list")).contains(QStringLiteral("result"));
            answered = ping && list;
        }
    });
    QThread::msleep(1500); // the main thread is "frozen" while the client talks to the worker
    client.join();
    EXPECT_TRUE(answered);
    EXPECT_GE(pingMs, 0);
    EXPECT_LT(pingMs, 1000);
}

TEST(Threading, HandlersReadersAndSignalsRunOnTheMainThread)
{
    Server s;
    s.setThreading(ServerThreading::WorkerThread);
    QThread *mainThread = QThread::currentThread();
    QThread *toolThread = nullptr;
    QThread *readerThread = nullptr;
    QThread *signalThread = nullptr;
    ToolDefinition def;
    def.name = QStringLiteral("where");
    s.addTool(def, [&](const QJsonObject &) {
        toolThread = QThread::currentThread();
        return ToolResult::text(QStringLiteral("here"));
    });
    ResourceDefinition res;
    res.uri = QStringLiteral("test://where");
    res.name = QStringLiteral("where");
    s.addResource(res, [&](const QString &) {
        readerThread = QThread::currentThread();
        return ResourceContents::fromText(QStringLiteral("read"));
    });
    QObject::connect(&s, &Server::sessionStarted, &s,
                     [&] { signalThread = QThread::currentThread(); });
    const QString name = uniqueName(QStringLiteral("where"));
    ASSERT_TRUE(s.listenLocal(name));

    LocalClient c(name);
    c.initialize();
    EXPECT_EQ(c.callToolText(QStringLiteral("where")), QStringLiteral("here"));
    const QJsonObject r =
            c.request(QStringLiteral("resources/read"), { { QStringLiteral("uri"), res.uri } });
    EXPECT_TRUE(QJsonDocument(r).toJson().contains("read"))
            << QJsonDocument(r).toJson().toStdString();
    EXPECT_TRUE(waitUntil([&] { return signalThread != nullptr; }));
    EXPECT_EQ(toolThread, mainThread);
    EXPECT_EQ(readerThread, mainThread);
    EXPECT_EQ(signalThread, mainThread);
    EXPECT_TRUE(waitUntil([&] { return s.sessionCount() == 1; }));
}

TEST(Threading, ACallMadeDuringABlockRunsOnceTheMainThreadIsBack)
{
    Server s;
    s.setThreading(ServerThreading::WorkerThread);
    ToolDefinition def;
    def.name = QStringLiteral("echo");
    s.addTool(def, [](const QJsonObject &) {
        return ToolResult::text(QStringLiteral("late but fine"));
    });
    const QString name = uniqueName(QStringLiteral("late"));
    ASSERT_TRUE(s.listenLocal(name));

    std::atomic<bool> sent = false;
    QJsonObject result;
    std::thread client([&] {
        ThreadClient c(name);
        c.request(1, QStringLiteral("initialize"), initializeParams());
        sent = true;
        result = c.request(2, QStringLiteral("tools/call"),
                           { { QStringLiteral("name"), QStringLiteral("echo") } }, 5000);
    });
    while (!sent)
        QThread::msleep(5);
    QThread::msleep(500); // blocked: the call waits for this thread...
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < 2000)
        spin(20); // ...and runs once the event loop is back
    client.join(); // orders the client's writes before the reads below
    const QString text = resultText(result.value(QStringLiteral("result")).toObject());
    EXPECT_EQ(text, QStringLiteral("late but fine"));
}

TEST(Threading, DestroyingTheServerRunsTheCancelCallbacksOfCallsInFlight)
{
    std::atomic<int> cancelled = 0;
    QThread *cancelThread = nullptr;
    ToolCall held; // outlives the server: dropping the last handle would answer the call instead
    {
        Server s;
        s.setThreading(ServerThreading::WorkerThread);
        ToolDefinition def;
        def.name = QStringLiteral("hold");
        s.addAsyncTool(def, [&](const ToolCall &call) {
            held = call;
            call.onCancelled([&] {
                ++cancelled;
                cancelThread = QThread::currentThread();
            });
        });
        const QString name = uniqueName(QStringLiteral("gone"));
        ASSERT_TRUE(s.listenLocal(name));
        LocalClient c(name);
        c.initialize();
        c.sendRequest(QStringLiteral("tools/call"),
                      { { QStringLiteral("name"), QStringLiteral("hold") } });
        ASSERT_TRUE(waitUntil([&] { return held.isValid(); }));
    } // ~Server ends the session on the worker, then runs the callback here
    EXPECT_EQ(cancelled, 1);
    EXPECT_EQ(cancelThread, QThread::currentThread());
}
