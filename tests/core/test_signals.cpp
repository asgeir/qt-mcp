// signal_watch / signal_unwatch.

#include <qtmcp/eventsource.h>
#include <qtmcp/introspectiontools.h>
#include <qtmcp/server.h>

#include "testobject.h"
#include "testsupport.h"

#include <QtCore/QPointer>
#include <QtCore/QThread>

#include <thread>

#include <qtmcp/objecttree.h>

#include <gtest/gtest.h>

using namespace QtMcp;
using namespace QtMcpTest;

namespace {

/// @brief Fixture with the introspection (and so the signal) tools and a TestObject under the application.
class SignalTest : public ::testing::Test
{
protected:
    /// @brief Installs the tools, creates the object, connects a client.
    void SetUp() override
    {
        name = uniqueName(QStringLiteral("signals"));
        installIntrospectionTools(server);
        ASSERT_TRUE(server.listenLocal(name));
        object = new TestObject(QCoreApplication::instance(), QStringLiteral("emitter"));
        client = std::make_unique<LocalClient>(name);
        client->initialize();
    }

    /// @brief Deletes the object.
    void TearDown() override { delete object; }

    /// @brief Calls a tool and returns the whole result.
    QJsonObject call(const QString &tool, const QJsonObject &args)
    {
        return client->callTool(tool, args);
    }
    /// @brief Calls a tool and returns its text.
    QString text(const QString &tool, const QJsonObject &args)
    {
        return client->callToolText(tool, args);
    }
    /// @brief Calls a tool and reports whether it failed.
    bool fails(const QString &tool, const QJsonObject &args)
    {
        return call(tool, args).value(QStringLiteral("isError")).toBool();
    }

    /// @brief Starts a watch and returns its structured result.
    QJsonObject watch(const QString &spec, const QString &signal)
    {
        return call(QStringLiteral("signal_watch"),
                    { { QStringLiteral("object"), spec }, { QStringLiteral("signal"), signal } })
                .value(QStringLiteral("structuredContent"))
                .toObject();
    }

    /// @brief The "signals" events after @p since, as text.
    QString eventsSince(const QJsonObject &watchResult)
    {
        spin(20); // events from other threads would be queued; these aren't, but be safe
        return text(QStringLiteral("events_read"),
                    { { QStringLiteral("sources"), QJsonArray{ QStringLiteral("signals") } },
                      { QStringLiteral("sinceSequence"),
                        watchResult.value(QStringLiteral("lastSequence")) } });
    }

    Server server; ///< Server under test.
    QString name; ///< Local socket name.
    TestObject *object = nullptr; ///< "emitter", child of the application.
    std::unique_ptr<LocalClient> client; ///< Initialized client.
};

} // namespace

TEST_F(SignalTest, ToolsAndSourceAreInstalled)
{
    EXPECT_TRUE(server.hasTool(QStringLiteral("signal_watch")));
    EXPECT_TRUE(server.hasTool(QStringLiteral("signal_unwatch")));
    bool found = false;
    for (const EventSource *s : server.eventSources())
        found = found || s->name() == QLatin1StringView("signals");
    EXPECT_TRUE(found);
}

TEST_F(SignalTest, EmissionsBecomeEventsWithArguments)
{
    const QJsonObject w = watch(QStringLiteral("emitter"), QStringLiteral("objectNameChanged"));
    ASSERT_TRUE(w.contains(QStringLiteral("watch")));
    EXPECT_EQ(w.value(QStringLiteral("signals")).toArray(),
              QJsonArray{ QStringLiteral("objectNameChanged(QString)") });
    object->setObjectName(QStringLiteral("renamed"));
    const QString t = eventsSince(w);
    EXPECT_TRUE(t.contains(QStringLiteral("objectNameChanged(\"renamed\")"))) << t.toStdString();
    EXPECT_TRUE(t.contains(ObjectTree::idFor(object))) << t.toStdString();
}

TEST_F(SignalTest, NameWatchesEveryOverloadAndSignatureOnlyOne)
{
    const QJsonObject all = watch(QStringLiteral("emitter"), QStringLiteral("pinged"));
    EXPECT_EQ(all.value(QStringLiteral("signals")).toArray().size(), 2);
    const QJsonObject one =
            watch(QStringLiteral("emitter"), QStringLiteral("pinged(int, const QString &)"));
    EXPECT_EQ(one.value(QStringLiteral("signals")).toArray(),
              QJsonArray{ QStringLiteral("pinged(int,QString)") });

    Q_EMIT object->pinged(3, QStringLiteral("x"));
    Q_EMIT object->pinged();
    const QString t = eventsSince(all);
    EXPECT_EQ(t.count(QStringLiteral("pinged(3, \"x\")")), 2) << t.toStdString(); // both watches
    EXPECT_EQ(t.count(QStringLiteral("pinged() {")), 1)
            << t.toStdString(); // the message, not the data
}

TEST_F(SignalTest, ArgumentsJsonCannotExpressDontBreakIt)
{
    const QJsonObject w = watch(QStringLiteral("emitter"), QStringLiteral("sentOpaque"));
    Q_EMIT object->sentOpaque(Opaque{ 7 });
    EXPECT_TRUE(eventsSince(w).contains(QStringLiteral("sentOpaque(")))
            << eventsSince(w).toStdString();
}

TEST_F(SignalTest, Errors)
{
    EXPECT_TRUE(fails(QStringLiteral("signal_watch"),
                      { { QStringLiteral("object"), QStringLiteral("nobody") },
                        { QStringLiteral("signal"), QStringLiteral("x") } }));
    const QString unknown = text(QStringLiteral("signal_watch"),
                                 { { QStringLiteral("object"), QStringLiteral("emitter") },
                                   { QStringLiteral("signal"), QStringLiteral("nosuch") } });
    EXPECT_TRUE(unknown.contains(QStringLiteral("no signal 'nosuch'"))) << unknown.toStdString();
    EXPECT_TRUE(unknown.contains(QStringLiteral("pinged")))
            << unknown.toStdString(); // lists what there is
    // A slot is not a signal.
    EXPECT_TRUE(fails(QStringLiteral("signal_watch"),
                      { { QStringLiteral("object"), QStringLiteral("emitter") },
                        { QStringLiteral("signal"), QStringLiteral("poke") } }));

    EXPECT_TRUE(fails(QStringLiteral("signal_unwatch"), { }));
    EXPECT_TRUE(text(QStringLiteral("signal_unwatch"), { { QStringLiteral("watch"), 1e300 } })
                        .contains(QStringLiteral("Active watches: none")));
}

TEST_F(SignalTest, UnwatchStopsEvents)
{
    const QJsonObject w = watch(QStringLiteral("emitter"), QStringLiteral("poked"));
    const int id = w.value(QStringLiteral("watch")).toInt();
    EXPECT_TRUE(text(QStringLiteral("signal_unwatch"), { { QStringLiteral("watch"), id } })
                        .contains(QStringLiteral("poked()")));
    object->poke();
    EXPECT_FALSE(eventsSince(w).contains(QStringLiteral("poked()")));
    EXPECT_TRUE(fails(QStringLiteral("signal_unwatch"), { { QStringLiteral("watch"), id } }));

    watch(QStringLiteral("emitter"), QStringLiteral("poked"));
    watch(QStringLiteral("emitter"), QStringLiteral("pinged"));
    EXPECT_TRUE(text(QStringLiteral("signal_unwatch"), { { QStringLiteral("all"), true } })
                        .contains(QStringLiteral("Ended 2")));
}

TEST_F(SignalTest, WatchEndsWithTheObject)
{
    const auto *temp = new TestObject(object, QStringLiteral("temporary"));
    const QJsonObject w = watch(QStringLiteral("temporary"), QStringLiteral("poked"));
    const int id = w.value(QStringLiteral("watch")).toInt();
    delete temp;
    const QString t = eventsSince(w);
    EXPECT_TRUE(t.contains(QStringLiteral("was destroyed; watch %1 ended").arg(id)))
            << t.toStdString();
    EXPECT_TRUE(fails(QStringLiteral("signal_unwatch"), { { QStringLiteral("watch"), id } }));
}

TEST_F(SignalTest, WatchLimit)
{
    for (int i = 0; i < 64; ++i)
        ASSERT_FALSE(watch(QStringLiteral("emitter"), QStringLiteral("poked")).isEmpty()) << i;
    const QString t = text(QStringLiteral("signal_watch"),
                           { { QStringLiteral("object"), QStringLiteral("emitter") },
                             { QStringLiteral("signal"), QStringLiteral("poked") } });
    EXPECT_TRUE(t.contains(QStringLiteral("Too many watches"))) << t.toStdString();
}

TEST_F(SignalTest, ObjectsInOtherThreadsAreRefused)
{
    // Qt can't parent an object across threads, but a roots provider can expose one.
    QThread thread;
    TestObject remote(nullptr, QStringLiteral("remote"));
    remote.moveToThread(&thread);
    QPointer<QObject> exposed(&remote);
    ObjectTree::addRootsProvider(QStringLiteral("test-other-thread"), [exposed] {
        return exposed ? QObjectList{ exposed.data() } : QObjectList{ };
    });
    const QString t = text(QStringLiteral("signal_watch"),
                           { { QStringLiteral("object"), QStringLiteral("remote") },
                             { QStringLiteral("signal"), QStringLiteral("poked") } });
    EXPECT_TRUE(t.contains(QStringLiteral("another thread"))) << t.toStdString();
    exposed.clear();
    ObjectTree::addRootsProvider(QStringLiteral("test-other-thread"),
                                 [] { return QObjectList{ }; });
}

TEST_F(SignalTest, InstallingTwiceKeepsOneSourceAndTheWatches)
{
    const QJsonObject w = watch(QStringLiteral("emitter"), QStringLiteral("poked"));
    const auto sourcesBefore = server.eventSources().size();
    installIntrospectionTools(server);
    EXPECT_EQ(server.eventSources().size(), sourcesBefore);
    object->poke();
    EXPECT_TRUE(eventsSince(w).contains(QStringLiteral("poked()")));
}

TEST_F(SignalTest, DefaultArgumentClonesAreLeftOutByName)
{
    // TestObject::nudged(int amount = 1): moc also generates nudged(), emitted along with it.
    const QJsonObject byName = watch(QStringLiteral("emitter"), QStringLiteral("nudged"));
    EXPECT_EQ(byName.value(QStringLiteral("signals")).toArray(),
              QJsonArray{ QStringLiteral("nudged(int)") });
    const QJsonObject clone = watch(QStringLiteral("emitter"), QStringLiteral("nudged()"));
    EXPECT_EQ(clone.value(QStringLiteral("signals")).toArray(),
              QJsonArray{ QStringLiteral("nudged()") });
    Q_EMIT object->nudged(5);
    const QString t = eventsSince(byName);
    EXPECT_EQ(t.count(QStringLiteral("nudged(5) {")), 1) << t.toStdString();
}

TEST_F(SignalTest, EmissionsFromAnotherThreadAreRecordedOnTheMainThread)
{
    // Regression: a worker emitting a main-thread object's signal ran the JSON
    // conversion and the recursion guard on the worker.
    const QJsonObject w = watch(QStringLiteral("emitter"), QStringLiteral("pinged(int,QString)"));
    std::thread worker([this] { Q_EMIT object->pinged(5, QStringLiteral("from a worker")); });
    worker.join();
    const QString t = eventsSince(w);
    EXPECT_TRUE(t.contains(QStringLiteral("pinged(5, \"from a worker\")"))) << t.toStdString();
}
