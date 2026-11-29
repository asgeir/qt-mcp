// Asynchronous tool calls: completion, progress, cancellation and lifetime.

#include <qtmcp/server.h>

#include "testsupport.h"

#include <QtCore/QPointer>

#include <gtest/gtest.h>

using namespace QtMcp;
using namespace QtMcpTest;

namespace {

/// @brief Fixture with a server whose "async" tool stores its call for the test to drive.
class ToolCallTest : public ::testing::Test
{
protected:
    /// @brief Starts the server and registers the capturing tool.
    void SetUp() override
    {
        name = uniqueName(QStringLiteral("toolcall"));
        ASSERT_TRUE(server.listenLocal(name));
        ToolDefinition def;
        def.name = QStringLiteral("async");
        server.addAsyncTool(def, [this](const ToolCall &call) { pending = call; });
    }

    /// @brief Builds tools/call params, optionally requesting progress.
    static QJsonObject callParams(const QJsonValue &progressToken = { })
    {
        QJsonObject p{ { QStringLiteral("name"), QStringLiteral("async") },
                       { QStringLiteral("arguments"), QJsonObject{ { QStringLiteral("k"), 1 } } } };
        if (!progressToken.isUndefined()) {
            p.insert(QStringLiteral("_meta"),
                     QJsonObject{ { QStringLiteral("progressToken"), progressToken } });
        }
        return p;
    }

    Server server; ///< Server under test.
    QString name; ///< Local socket name.
    ToolCall pending; ///< The last call made to the "async" tool.
};

} // namespace

TEST(ToolCallHandle, DefaultConstructedIsInert)
{
    const ToolCall call;
    EXPECT_FALSE(call.isValid());
    EXPECT_TRUE(call.isFinished());
    EXPECT_FALSE(call.isCancelled());
    EXPECT_TRUE(call.toolName().isEmpty());
    EXPECT_TRUE(call.arguments().isEmpty());
    EXPECT_TRUE(call.sessionId().isEmpty());
    EXPECT_EQ(call.context(), nullptr);
    call.finish(ToolResult::text(QStringLiteral("x")));
    call.reportProgress(1);
    call.onCancelled([] { });
}

TEST_F(ToolCallTest, FinishesLaterWithProgress)
{
    LocalClient c(name);
    c.initialize();
    const int id = c.sendRequest(QStringLiteral("tools/call"), callParams(QStringLiteral("tok")));
    ASSERT_TRUE(waitUntil([&] { return pending.isValid(); }));

    EXPECT_EQ(pending.toolName(), QStringLiteral("async"));
    EXPECT_EQ(pending.arguments().value(QStringLiteral("k")).toInt(), 1);
    EXPECT_FALSE(pending.sessionId().isEmpty());
    EXPECT_FALSE(pending.isFinished());
    ASSERT_NE(pending.context(), nullptr);
    QPointer<QObject> context = pending.context();

    pending.reportProgress(1, 2, QStringLiteral("half"));
    pending.reportProgress(2);
    ASSERT_TRUE(c.waitForNotification(QStringLiteral("notifications/progress")));
    const QJsonObject p = c.notifications().constLast().value(QStringLiteral("params")).toObject();
    EXPECT_TRUE(waitUntil([&] { return c.notifications().size() >= 2; }));
    const QJsonObject first = c.notifications()
                                      .at(c.notifications().size() - 2)
                                      .value(QStringLiteral("params"))
                                      .toObject();
    EXPECT_EQ(first.value(QStringLiteral("progressToken")).toString(), QStringLiteral("tok"));
    EXPECT_EQ(first.value(QStringLiteral("total")).toDouble(), 2);
    EXPECT_EQ(first.value(QStringLiteral("message")).toString(), QStringLiteral("half"));
    EXPECT_FALSE(p.contains(QStringLiteral("total")));

    pending.finish(ToolResult::text(QStringLiteral("done")));
    pending.finish(ToolResult::text(QStringLiteral("again"))); // ignored
    EXPECT_TRUE(pending.isFinished());
    const QJsonObject r = c.waitForResponse(id);
    EXPECT_EQ(resultText(r.value(QStringLiteral("result")).toObject()), QStringLiteral("done"));
    EXPECT_TRUE(waitUntil([&] { return context.isNull(); }));

    pending.reportProgress(3); // after finish: no-op
}

TEST_F(ToolCallTest, ProgressWithoutTokenIsDropped)
{
    LocalClient c(name);
    c.initialize();
    const int id = c.sendRequest(QStringLiteral("tools/call"), callParams());
    ASSERT_TRUE(waitUntil([&] { return pending.isValid(); }));
    const qsizetype from = c.notifications().size();
    pending.reportProgress(1);
    EXPECT_FALSE(c.waitForNotification(QStringLiteral("notifications/progress"), 200, from));
    pending.fail(QStringLiteral("nope"));
    EXPECT_TRUE(c.waitForResponse(id)
                        .value(QStringLiteral("result"))
                        .toObject()
                        .value(QStringLiteral("isError"))
                        .toBool());
}

TEST_F(ToolCallTest, DroppingTheLastHandleAnswersWithAnError)
{
    LocalClient c(name);
    c.initialize();
    const int id = c.sendRequest(QStringLiteral("tools/call"), callParams());
    ASSERT_TRUE(waitUntil([&] { return pending.isValid(); }));
    pending = ToolCall();
    const QJsonObject r = c.waitForResponse(id).value(QStringLiteral("result")).toObject();
    EXPECT_TRUE(r.value(QStringLiteral("isError")).toBool());
    EXPECT_TRUE(resultText(r).contains(QStringLiteral("did not produce a result")));
}

TEST_F(ToolCallTest, ClientCancellationSuppressesResponse)
{
    LocalClient c(name);
    c.initialize();
    const int id = c.sendRequest(QStringLiteral("tools/call"), callParams());
    ASSERT_TRUE(waitUntil([&] { return pending.isValid(); }));
    int cancelled = 0;
    pending.onCancelled([&] { ++cancelled; });

    c.notify(QStringLiteral("notifications/cancelled"), { { QStringLiteral("requestId"), id } });
    ASSERT_TRUE(waitUntil([&] { return pending.isCancelled(); }));
    EXPECT_EQ(cancelled, 1);
    EXPECT_TRUE(pending.isFinished());
    EXPECT_TRUE(c.waitForResponse(id, 300).isEmpty());

    pending.onCancelled([&] { ++cancelled; }); // after finish: ignored
    EXPECT_EQ(cancelled, 1);

    // Cancelling an unknown request is harmless.
    c.notify(QStringLiteral("notifications/cancelled"), { { QStringLiteral("requestId"), 12345 } });
    EXPECT_TRUE(c.request(QStringLiteral("ping")).contains(QStringLiteral("result")));
}

TEST_F(ToolCallTest, DisconnectCancelsInFlightCalls)
{
    bool cancelled = false;
    {
        LocalClient c(name);
        c.initialize();
        c.sendRequest(QStringLiteral("tools/call"), callParams());
        ASSERT_TRUE(waitUntil([&] { return pending.isValid(); }));
        pending.onCancelled([&] { cancelled = true; });
    }
    EXPECT_TRUE(waitUntil([&] { return cancelled; }));
    EXPECT_TRUE(pending.isCancelled());
    pending.reportProgress(1); // session gone: no-op
}

TEST_F(ToolCallTest, ServerDestroyedBeforeCallFinishes)
{
    auto s = std::make_unique<Server>();
    const QString n = uniqueName(QStringLiteral("gone"));
    ASSERT_TRUE(s->listenLocal(n));
    ToolCall held;
    ToolDefinition def;
    def.name = QStringLiteral("hold");
    s->addAsyncTool(def, [&](const ToolCall &call) { held = call; });
    LocalClient c(n);
    c.initialize();
    c.sendRequest(QStringLiteral("tools/call"),
                  { { QStringLiteral("name"), QStringLiteral("hold") } });
    ASSERT_TRUE(waitUntil([&] { return held.isValid(); }));
    s.reset();
    EXPECT_TRUE(held.isFinished());
    held.finish(ToolResult::text(QStringLiteral("late")));
    held.reportProgress(1);
}
