// WorkerThread mode: the transports and sessions on a worker thread (design 0015, phase 3).

#include <qtmcp/introspectiontools.h>
#include <qtmcp/server.h>

#include "testsupport.h"

#include <QtCore/QJsonDocument>
#include <QtCore/QThread>
#include <QtCore/QTimer>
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

// --- phase 4: the start timeout and app_status -------------------------------

namespace {

/// @brief A WorkerThread server with a short start timeout and a few tools.
struct TimeoutServer
{
    /// @brief Sets it up and listens on a unique name.
    explicit TimeoutServer(int timeoutMs = 300)
    {
        s.setThreading(ServerThreading::WorkerThread);
        ServerLimits l;
        l.guiResponseTimeoutMs = timeoutMs;
        s.setLimits(l);
        installStateTools(s); // app_status
        ToolDefinition def;
        def.name = QStringLiteral("echo");
        s.addTool(def, [this](const QJsonObject &) {
            ++ran;
            return ToolResult::text(QStringLiteral("ran"));
        });
        ToolDefinition slow;
        slow.name = QStringLiteral("slow");
        s.addAsyncTool(slow, [](const ToolCall &call) {
            // Started at once, but takes longer than the timeout to finish.
            QTimer::singleShot(600, call.context(), [call] {
                call.finish(ToolResult::text(QStringLiteral("slow but fine")));
            });
        });
        ResourceDefinition res;
        res.uri = QStringLiteral("test://r");
        res.name = QStringLiteral("r");
        s.addResource(res, [this](const QString &) {
            ++read;
            return ResourceContents::fromText(QStringLiteral("contents"));
        });
        name = uniqueName(QStringLiteral("timeout"));
        // Listen only after the tools above exist, so not in an initializer.
        // NOLINTNEXTLINE(cppcoreguidelines-prefer-member-initializer)
        listening = s.listenLocal(name);
    }

    Server s; ///< The server.
    QString name; ///< Its socket name.
    bool listening = false; ///< Whether listenLocal() worked.
    std::atomic<int> ran = 0; ///< Runs of "echo".
    std::atomic<int> read = 0; ///< Reads of test://r.
};

/// @brief Runs @p body on a thread with a ThreadClient while the main thread sleeps @p blockMs,
///        then lets the main thread's event loop run for @p afterMs.
void whileBlocked(const QString &name, int blockMs, int afterMs,
                  const std::function<void(ThreadClient &)> &body)
{
    std::atomic<bool> ready = false;
    std::thread client([&] {
        ThreadClient c(name);
        c.request(1, QStringLiteral("initialize"), initializeParams());
        ready = true;
        body(c);
    });
    while (!ready)
        QThread::msleep(5);
    QThread::msleep(blockMs);
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < afterMs)
        spin(20);
    client.join();
}

} // namespace

TEST(Threading, ACallTheMainThreadCannotStartInTimeFailsClearly)
{
    const TimeoutServer t;
    ASSERT_TRUE(t.listening);
    QJsonObject result;
    qint64 answeredAfter = -1;
    whileBlocked(t.name, 1200, 300, [&](ThreadClient &c) {
        QElapsedTimer e;
        e.start();
        result = c.request(2, QStringLiteral("tools/call"),
                           { { QStringLiteral("name"), QStringLiteral("echo") } }, 3000);
        answeredAfter = e.elapsed();
    });
    const QJsonObject r = result.value(QStringLiteral("result")).toObject();
    EXPECT_TRUE(r.value(QStringLiteral("isError")).toBool())
            << QJsonDocument(result).toJson().toStdString();
    EXPECT_TRUE(resultText(r).contains(QStringLiteral("main thread has not responded")))
            << resultText(r).toStdString();
    EXPECT_TRUE(resultText(r).contains(QStringLiteral("`echo` could not run")));
    EXPECT_GE(answeredAfter, 250);
    EXPECT_LT(answeredAfter, 1000); // answered during the block, not after it
    EXPECT_EQ(t.ran, 0); // and the handler didn't run late
}

TEST(Threading, AResourceReadTheMainThreadCannotStartInTimeFails)
{
    const TimeoutServer t;
    ASSERT_TRUE(t.listening);
    QJsonObject result;
    whileBlocked(t.name, 1000, 300, [&](ThreadClient &c) {
        result = c.request(2, QStringLiteral("resources/read"),
                           { { QStringLiteral("uri"), QStringLiteral("test://r") } }, 3000);
    });
    EXPECT_TRUE(result.value(QStringLiteral("error"))
                        .toObject()
                        .value(QStringLiteral("message"))
                        .toString()
                        .contains(QStringLiteral("reading test://r could not run")))
            << QJsonDocument(result).toJson().toStdString();
    EXPECT_EQ(t.read, 0);
}

TEST(Threading, ACallThatStartedInTimeMayRunLonger)
{
    const TimeoutServer t;
    ASSERT_TRUE(t.listening);
    LocalClient c(t.name);
    c.initialize();
    EXPECT_EQ(c.callToolText(QStringLiteral("slow")), QStringLiteral("slow but fine"));
}

TEST(Threading, ATimeoutOfZeroWaits)
{
    const TimeoutServer t(0);
    ASSERT_TRUE(t.listening);
    QJsonObject result;
    whileBlocked(t.name, 700, 500, [&](ThreadClient &c) {
        result = c.request(2, QStringLiteral("tools/call"),
                           { { QStringLiteral("name"), QStringLiteral("echo") } }, 3000);
    });
    EXPECT_EQ(resultText(result.value(QStringLiteral("result")).toObject()), QStringLiteral("ran"));
}

TEST(Threading, AppStatusReportsABlockWhileItLasts)
{
    const TimeoutServer t(2000); // long enough that the waiting call is still waiting
    ASSERT_TRUE(t.listening);
    QJsonObject during;
    whileBlocked(t.name, 1200, 200, [&](ThreadClient &c) {
        // A call that waits for the main thread, then the status while it waits.
        c.request(2, QStringLiteral("tools/call"),
                  { { QStringLiteral("name"), QStringLiteral("echo") } }, 50);
        QThread::msleep(600);
        during = c.request(3, QStringLiteral("tools/call"),
                           { { QStringLiteral("name"), QStringLiteral("app_status") } }, 1000);
    });
    const QJsonObject status = during.value(QStringLiteral("result"))
                                       .toObject()
                                       .value(QStringLiteral("structuredContent"))
                                       .toObject();
    EXPECT_EQ(status.value(QStringLiteral("threading")).toString(), QStringLiteral("WorkerThread"));
    EXPECT_FALSE(status.value(QStringLiteral("mainThreadResponding")).toBool())
            << QJsonDocument(during).toJson().toStdString();
    EXPECT_GE(status.value(QStringLiteral("mainThreadUnresponsiveMs")).toInt(), 300);
    EXPECT_EQ(status.value(QStringLiteral("callsWaitingToStart")).toInt(), 1);

    // Afterwards it is responding again.
    LocalClient c(t.name);
    c.initialize();
    const QJsonObject after = c.callTool(QStringLiteral("app_status"));
    EXPECT_TRUE(after.value(QStringLiteral("structuredContent"))
                        .toObject()
                        .value(QStringLiteral("mainThreadResponding"))
                        .toBool());
}

TEST(Threading, AppStatusInGuiThreadModeSaysSo)
{
    Server s;
    s.setThreading(ServerThreading::GuiThread);
    installStateTools(s);
    const QString name = uniqueName(QStringLiteral("guistatus"));
    ASSERT_TRUE(s.listenLocal(name));
    LocalClient c(name);
    c.initialize();
    const QJsonObject r = c.callTool(QStringLiteral("app_status"));
    const QJsonObject status = r.value(QStringLiteral("structuredContent")).toObject();
    EXPECT_EQ(status.value(QStringLiteral("threading")).toString(), QStringLiteral("GuiThread"));
    EXPECT_TRUE(status.value(QStringLiteral("mainThreadResponding")).toBool());
    EXPECT_TRUE(resultText(r).contains(QStringLiteral("QTMCP_THREADED=1")))
            << resultText(r).toStdString();
}
