// The notebook example's automation interface (examples/notebook/, design 0033): over its
// local socket, with a scripted Asker standing in for the user's dialogs.

#include "automation.h"
#include "notesstore.h"

#include "testsupport.h"

#include <QtCore/QJsonArray>

#include <gtest/gtest.h>

#include <functional>

using namespace SondeTest;

namespace {

/// @brief Answers as a test says, and records what it was asked.
class ScriptedAsker : public Asker
{
public:
    void askToConnect(const Sonde::SessionRequest &request) override
    {
        connections << request;
        if (letIn) {
            request.approve();
        } else {
            request.deny(QStringLiteral("Not this one"));
        }
    }

    void askToDelete(const QString &title, const Sonde::ToolCall &call,
                     std::function<void(bool)> answer) override
    {
        Q_UNUSED(call);
        deletions << title;
        if (deferDelete) {
            pendingAnswer = std::move(answer);
        } else {
            answer(agreeToDelete);
        }
    }

    bool letIn = true; ///< Whether clients are let in.
    bool agreeToDelete = false; ///< The answer to a deletion.
    bool deferDelete = false; ///< Whether to keep the deletion's answer for later.
    std::function<void(bool)> pendingAnswer; ///< A kept answer.
    QList<Sonde::SessionRequest> connections; ///< What it was asked to let in.
    QStringList deletions; ///< What it was asked to delete.
};

/// @brief A notebook with two notes, its automation interface listening.
class NotebookTest : public ::testing::Test
{
protected:
    /// @brief Adds the two notes and starts listening.
    void SetUp() override
    {
        store.append(QStringLiteral("Groceries"), QStringLiteral("Milk"));
        store.append(QStringLiteral("Ideas"), QStringLiteral("A better notebook"));
        store.undoStack()->clear();
        name = uniqueName(QStringLiteral("notebook"));
        ASSERT_TRUE(automation.start(name));
    }

    /// @brief The note titles, as note_list gives them.
    static QStringList titles(LocalClient &c)
    {
        QStringList list;
        const QJsonObject r = c.callTool(QStringLiteral("note_list"));
        const QJsonArray all = r.value(QStringLiteral("structuredContent"))
                                       .toObject()
                                       .value(QStringLiteral("titles"))
                                       .toArray();
        for (const auto &t : all)
            list << t.toString();
        return list;
    }

    /// @brief Whether a tool result is an error.
    static bool isError(const QJsonObject &result)
    {
        return result.value(QStringLiteral("isError")).toBool();
    }

    NotesStore store; ///< The notes.
    ScriptedAsker asker; ///< The "user".
    Automation automation{ &store, &asker }; ///< The interface under test.
    QString name; ///< Its socket.
};

} // namespace

TEST_F(NotebookTest, ARefusedClientCantReadAnything)
{
    asker.letIn = false;
    LocalClient c(name);
    const QJsonObject r = c.initialize();
    EXPECT_EQ(
            r.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString(),
            QStringLiteral("Not this one"));
    ASSERT_EQ(asker.connections.size(), 1);
    EXPECT_TRUE(waitUntil([&] { return c.socket().state() == QLocalSocket::UnconnectedState; }));
    EXPECT_TRUE(automation.clients().isEmpty());
}

TEST_F(NotebookTest, AnApprovedClientReadsAndAppends)
{
    LocalClient c(name);
    c.initialize();
    ASSERT_EQ(asker.connections.size(), 1);
    EXPECT_EQ(asker.connections.at(0).clientName(), QStringLiteral("gtest"));
    EXPECT_EQ(titles(c), (QStringList{ QStringLiteral("Groceries"), QStringLiteral("Ideas") }));
    EXPECT_EQ(c.callToolText(QStringLiteral("note_read"),
                             { { QStringLiteral("title"), QStringLiteral("Groceries") } }),
              QStringLiteral("Milk"));
    EXPECT_TRUE(isError(c.callTool(QStringLiteral("note_read"),
                                   { { QStringLiteral("title"), QStringLiteral("Nope") } })));

    EXPECT_FALSE(isError(c.callTool(QStringLiteral("note_append"),
                                    { { QStringLiteral("title"), QStringLiteral("Groceries") },
                                      { QStringLiteral("text"), QStringLiteral("Eggs") } })));
    EXPECT_EQ(store.notes().at(0).text, QStringLiteral("Milk\nEggs"));
    // Through the same undo stack as an edit by hand.
    store.undoStack()->undo();
    EXPECT_EQ(store.notes().at(0).text, QStringLiteral("Milk"));
}

TEST_F(NotebookTest, TheToolsCheckTheirArguments)
{
    LocalClient c(name);
    c.initialize();
    const QJsonObject r = c.callTool(QStringLiteral("note_append"),
                                     { { QStringLiteral("title"), QString(101, u'x') },
                                       { QStringLiteral("text"), QStringLiteral("x") } });
    EXPECT_TRUE(isError(r));
    EXPECT_TRUE(resultText(r).contains(QStringLiteral("1 to 100")));
    EXPECT_EQ(store.notes().size(), 2);
}

TEST_F(NotebookTest, ADeclinedDeletionDeletesNothing)
{
    LocalClient c(name);
    c.initialize();
    const QJsonObject r = c.callTool(QStringLiteral("note_delete"),
                                     { { QStringLiteral("title"), QStringLiteral("Ideas") } });
    EXPECT_TRUE(isError(r));
    EXPECT_TRUE(resultText(r).contains(QStringLiteral("didn't agree")));
    EXPECT_EQ(asker.deletions, QStringList{ QStringLiteral("Ideas") });
    EXPECT_EQ(store.notes().size(), 2);
}

TEST_F(NotebookTest, AnAgreedDeletionCanBeUndone)
{
    asker.deferDelete = true;
    LocalClient c(name);
    c.initialize();
    const int id = c.sendRequest(
            QStringLiteral("tools/call"),
            { { QStringLiteral("name"), QStringLiteral("note_delete") },
              { QStringLiteral("arguments"),
                QJsonObject{ { QStringLiteral("title"), QStringLiteral("Ideas") } } } });
    // The call waits for the user, and the notebook keeps working meanwhile.
    ASSERT_TRUE(waitUntil([&] { return static_cast<bool>(asker.pendingAnswer); }));
    EXPECT_EQ(titles(c).size(), 2);
    asker.pendingAnswer(true);
    const QJsonObject r = c.waitForResponse(id).value(QStringLiteral("result")).toObject();
    EXPECT_FALSE(isError(r)) << resultText(r).toStdString();
    EXPECT_EQ(store.notes().size(), 1);
    store.undoStack()->undo();
    EXPECT_EQ(store.notes().size(), 2);
}

TEST_F(NotebookTest, ClientsAreListedAndCanBeDisconnected)
{
    int changes = 0;
    QObject::connect(&automation, &Automation::clientsChanged, [&] { ++changes; });
    LocalClient c(name);
    c.initialize();
    ASSERT_TRUE(waitUntil([&] { return automation.clients().size() == 1; }));
    // With the server on a worker thread, sessions() lists the client as soon as the worker
    // has it, and sessionStarted (so clientsChanged) arrives through this thread's event loop
    // a moment later: wait for the signal itself.
    EXPECT_TRUE(waitUntil([&] { return changes >= 1; }));
    automation.disconnectClient(automation.clients().at(0).id);
    EXPECT_TRUE(waitUntil([&] { return c.socket().state() == QLocalSocket::UnconnectedState; }));
    // The client's socket can close before the worker has dropped the session.
    EXPECT_TRUE(waitUntil([&] { return automation.clients().isEmpty(); }));
}

TEST_F(NotebookTest, StoppingDisconnectsEveryClient)
{
    LocalClient c(name);
    c.initialize();
    ASSERT_TRUE(waitUntil([&] { return automation.clients().size() == 1; }));
    automation.stop();
    EXPECT_FALSE(automation.isRunning());
    EXPECT_TRUE(waitUntil([&] { return c.socket().state() == QLocalSocket::UnconnectedState; }));
    const LocalClient late(name);
    EXPECT_FALSE(late.isConnected());
}
