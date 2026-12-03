// ui_open / ui_close.

#include "guifixture.h"

#include <sonde/eventsource.h>
#include <sonde/objecttree.h>

#include <QtCore/QPointer>

using namespace Sonde;
using namespace SondeTest;

namespace {

/// @brief GuiTest plus helpers for the QML window tools.
class QmlWindowTest : public GuiTest
{
protected:
    /// @brief Closes any window the test left open.
    void TearDown() override
    {
        call(QStringLiteral("ui_close"), { { QStringLiteral("all"), true } });
        GuiTest::TearDown();
    }

    /// @brief Opens a window and returns the whole result.
    QJsonObject open(const QString &qml, const QJsonObject &extra = { })
    {
        QJsonObject args = extra;
        args.insert(QStringLiteral("qml"), qml);
        return call(QStringLiteral("ui_open"), args);
    }

    /// @brief The window an open() result names.
    static QQuickWindow *windowOf(const QJsonObject &result)
    {
        const QString id = result.value(QStringLiteral("structuredContent"))
                                   .toObject()
                                   .value(QStringLiteral("window"))
                                   .toString();
        return qobject_cast<QQuickWindow *>(ObjectTree::find(id).value_or(nullptr));
    }

    /// @brief The QML object called @p objectName in @p window.
    static QObject *child(QQuickWindow *window, const char *objectName)
    {
        return window ? window->findChild<QObject *>(QString::fromLatin1(objectName)) : nullptr;
    }
};

} // namespace

TEST_F(QmlWindowTest, BindsToApplicationObjects)
{
    const QJsonObject r =
            open(QStringLiteral("import QtQuick\nWindow { width: 220; height: 90\n"
                                "  Text { objectName: 'label'; text: 'Checked: ' + c.checked + ', "
                                "slider: ' + s.value } }"),
                 { { QStringLiteral("objects"),
                     QJsonObject{ { QStringLiteral("c"), QStringLiteral("check") },
                                  { QStringLiteral("s"), QStringLiteral("slider") } } },
                   { QStringLiteral("title"), QStringLiteral("Agent view") } });
    ASSERT_FALSE(r.value(QStringLiteral("isError")).toBool()) << resultText(r).toStdString();
    EXPECT_TRUE(resultText(r).contains(QStringLiteral("c = "))) << resultText(r).toStdString();
    QQuickWindow *w = windowOf(r);
    ASSERT_NE(w, nullptr);
    EXPECT_TRUE(w->isVisible());
    EXPECT_EQ(w->title(), QStringLiteral("Agent view"));
    EXPECT_EQ(w->size(), QSize(220, 90));
    EXPECT_TRUE(w->flags() & Qt::WindowDoesNotAcceptFocus);
    EXPECT_NE(w->transientParent(), nullptr); // never a primary window
    EXPECT_EQ(child(w, "label")->property("text").toString(),
              QStringLiteral("Checked: false, slider: 0"));

    // Live: the binding follows the application's objects (properties with a NOTIFY signal).
    slider->setValue(42);
    check->setChecked(true);
    EXPECT_EQ(child(w, "label")->property("text").toString(),
              QStringLiteral("Checked: true, slider: 42"));

    // It is an ordinary window to the other tools, marked as ours.
    const QString windows = text(QStringLiteral("window_list"));
    EXPECT_TRUE(windows.contains(QStringLiteral("\"createdBy\": \"ui_open\""))
                || windows.contains(QStringLiteral("\"createdBy\":\"ui_open\"")))
            << windows.toStdString();
    const QJsonObject shot = call(QStringLiteral("window_screenshot"),
                                  { { QStringLiteral("window"), ObjectTree::idFor(w) } });
    EXPECT_FALSE(shot.value(QStringLiteral("isError")).toBool()) << resultText(shot).toStdString();
}

TEST_F(QmlWindowTest, NeverTheDefaultTarget)
{
    open(QStringLiteral("import QtQuick\nWindow { }"));
    // Input without a window goes to the application's window, not the new one.
    const QString t =
            text(QStringLiteral("input_keys"), { { QStringLiteral("keys"), QStringLiteral("A") } });
    EXPECT_TRUE(t.contains(QStringLiteral("Form Window"))
                || t.contains(QStringLiteral("Quick Window")))
            << t.toStdString();
}

TEST_F(QmlWindowTest, ItemRootIsWrappedInAWindow)
{
    const QJsonObject r = open(QStringLiteral("import QtQuick\nRectangle { objectName: 'box'; "
                                              "width: 120; height: 70; color: 'blue' }"));
    QQuickWindow *w = windowOf(r);
    ASSERT_NE(w, nullptr) << resultText(r).toStdString();
    EXPECT_EQ(w->size(), QSize(120, 70));
    auto *box = qobject_cast<QQuickItem *>(child(w, "box"));
    ASSERT_NE(box, nullptr);
    w->resize(200, 100);
    EXPECT_TRUE(QTest::qWaitFor([&] { return box->size() == QSizeF(200, 100); }, 2000))
            << box->width(); // fills the window

    const QJsonObject unsized = open(QStringLiteral("import QtQuick\nItem { }"),
                                     { { QStringLiteral("width"), 10000 } });
    EXPECT_EQ(windowOf(unsized)->size(), QSize(4096, 300)); // clamped width, default height
}

TEST_F(QmlWindowTest, ErrorsComeBackWithLines)
{
    QJsonObject r = open(QStringLiteral("import QtQuick\nItem {\n  width: nosuch(\n}"));
    EXPECT_TRUE(r.value(QStringLiteral("isError")).toBool());
    EXPECT_TRUE(resultText(r).contains(QStringLiteral("4:"))) << resultText(r).toStdString();

    r = open(QStringLiteral("import QtQml\nQtObject { }"));
    EXPECT_TRUE(resultText(r).contains(QStringLiteral("must be a Window or an Item")))
            << resultText(r).toStdString();

    r = open(QStringLiteral("import QtQuick\nItem { }"),
             { { QStringLiteral("objects"),
                 QJsonObject{ { QStringLiteral("Bad"), QStringLiteral("button") } } } });
    EXPECT_TRUE(resultText(r).contains(QStringLiteral("can't be a name")))
            << resultText(r).toStdString();
    r = open(QStringLiteral("import QtQuick\nItem { }"),
             { { QStringLiteral("objects"),
                 QJsonObject{ { QStringLiteral("sonde"), QStringLiteral("button") } } } });
    EXPECT_TRUE(r.value(QStringLiteral("isError")).toBool());
    r = open(QStringLiteral("import QtQuick\nItem { }"),
             { { QStringLiteral("objects"), QJsonObject{ { QStringLiteral("x"), 3 } } } });
    EXPECT_TRUE(resultText(r).contains(QStringLiteral("must be an object spec")))
            << resultText(r).toStdString();
    r = open(QStringLiteral("import QtQuick\nItem { }"),
             { { QStringLiteral("objects"),
                 QJsonObject{ { QStringLiteral("x"), QStringLiteral("nobody") } } } });
    EXPECT_TRUE(resultText(r).contains(QStringLiteral("objects.x:")))
            << resultText(r).toStdString();

    // Runtime warnings during creation are reported, but the window opens.
    r = open(QStringLiteral("import QtQuick\nItem { Component.onCompleted: "
                            "console.warn('careful'); width: undefinedThing }"));
    EXPECT_FALSE(r.value(QStringLiteral("isError")).toBool()) << resultText(r).toStdString();
    EXPECT_TRUE(resultText(r).contains(QStringLiteral("undefinedThing")))
            << resultText(r).toStdString();
    // A name that isn't defined may be the application's: the reply says how to pass it in.
    const QString hint = QStringLiteral("engine of their own, so pass it in 'objects'");
    EXPECT_TRUE(resultText(r).contains(hint)) << resultText(r).toStdString();
    r = open(QStringLiteral("import QtQuick\nItem { property var settings: ({})\n"
                            "  width: settings.window.width }"));
    EXPECT_TRUE(resultText(r).contains(QStringLiteral("Cannot read property")))
            << resultText(r).toStdString();
    EXPECT_TRUE(resultText(r).contains(hint)) << resultText(r).toStdString();
    r = open(QStringLiteral("import QtQuick\nItem { Component.onCompleted: "
                            "console.warn('careful') }"));
    EXPECT_FALSE(resultText(r).contains(hint)) << resultText(r).toStdString();
}

TEST_F(QmlWindowTest, ReplaceAndClose)
{
    const QJsonObject first = open(QStringLiteral("import QtQuick\nItem { objectName: 'one' }"));
    const QString id = first.value(QStringLiteral("structuredContent"))
                               .toObject()
                               .value(QStringLiteral("window"))
                               .toString();
    const QPointer<QQuickWindow> old = windowOf(first);

    // A broken replacement keeps the old window.
    EXPECT_TRUE(open(QStringLiteral("Item {"), { { QStringLiteral("replace"), id } })
                        .value(QStringLiteral("isError"))
                        .toBool());
    EXPECT_FALSE(old.isNull());

    const QJsonObject second = open(QStringLiteral("import QtQuick\nItem { objectName: 'two' }"),
                                    { { QStringLiteral("replace"), id } });
    EXPECT_TRUE(old.isNull());
    QQuickWindow *now = windowOf(second);
    ASSERT_NE(now, nullptr);
    EXPECT_NE(child(now, "two"), nullptr);

    // Titles work too, as for the other tools' "window" argument.
    now->setTitle(QStringLiteral("Agent window"));
    const QJsonObject third =
            open(QStringLiteral("import QtQuick\nItem { objectName: 'three' }"),
                 { { QStringLiteral("replace"), QStringLiteral("Agent window") } });
    now = windowOf(third);
    ASSERT_NE(now, nullptr) << resultText(third).toStdString();
    const QString nowId = ObjectTree::idFor(now);
    EXPECT_TRUE(text(QStringLiteral("ui_close"), { { QStringLiteral("window"), nowId } })
                        .startsWith(QStringLiteral("Closed")));
    EXPECT_TRUE(fails(QStringLiteral("ui_close"), { { QStringLiteral("window"), nowId } }));
    // Only windows the tool opened can be closed.
    const QString notOurs = text(QStringLiteral("ui_close"),
                                 { { QStringLiteral("window"), QStringLiteral("form") } });
    EXPECT_TRUE(notOurs.contains(QStringLiteral("was not opened by ui_open")))
            << notOurs.toStdString();
    EXPECT_TRUE(fails(QStringLiteral("ui_close"), { }));
    EXPECT_TRUE(form->isVisible());
}

TEST_F(QmlWindowTest, ClosedByTheUserIsForgotten)
{
    const QPointer<QQuickWindow> w = windowOf(open(QStringLiteral("import QtQuick\nItem { }")));
    ASSERT_FALSE(w.isNull());
    w->close();
    EXPECT_TRUE(QTest::qWaitFor([&] { return w.isNull(); }, 2000));
    EXPECT_TRUE(text(QStringLiteral("ui_close"), { { QStringLiteral("all"), true } })
                        .contains(QStringLiteral("Closed 0")));
}

TEST_F(QmlWindowTest, SondeEventsReachTheQml)
{
    auto *source = new EventSource(QStringLiteral("probe"));
    server.addEventSource(source);
    const QPointer<QQuickWindow> w = windowOf(open(QStringLiteral(
            "import QtQuick\nItem { id: root; objectName: 'sink'; property string last\n"
            "  Connections { target: sonde; function onEvent(e) { if (e.source === 'probe') "
            "root.last = e.message } } }")));
    ASSERT_FALSE(w.isNull());
    source->emitEvent(LogLevel::Warning, QStringLiteral("hello from C++"));
    EXPECT_EQ(child(w, "sink")->property("last").toString(), QStringLiteral("hello from C++"));
}

TEST_F(QmlWindowTest, DestroyedObjectsBecomeNull)
{
    auto *temp = new QLabel(QStringLiteral("temporary"), form.get());
    temp->setObjectName(QStringLiteral("temporaryLabel"));
    const QPointer<QQuickWindow> w = windowOf(open(
            QStringLiteral("import QtQuick\nText { objectName: 'shown'; text: label ? label.text : "
                           "'gone' }"),
            { { QStringLiteral("objects"),
                QJsonObject{ { QStringLiteral("label"), QStringLiteral("temporaryLabel") } } } }));
    ASSERT_FALSE(w.isNull());
    EXPECT_EQ(child(w, "shown")->property("text").toString(), QStringLiteral("temporary"));
    delete temp;
    EXPECT_EQ(child(w, "shown")->property("text").toString(), QStringLiteral("gone"));
}

TEST_F(QmlWindowTest, WindowLimit)
{
    for (int i = 0; i < 16; ++i) {
        ASSERT_FALSE(open(QStringLiteral("import QtQuick\nItem { }"))
                             .value(QStringLiteral("isError"))
                             .toBool())
                << i;
    }
    EXPECT_TRUE(resultText(open(QStringLiteral("import QtQuick\nItem { }")))
                        .contains(QStringLiteral("Too many windows")));
}

TEST_F(QmlWindowTest, InstallingTwiceIsHarmless)
{
    installQmlWindowTools(server);
    EXPECT_TRUE(server.hasTool(QStringLiteral("ui_open")));
    EXPECT_FALSE(open(QStringLiteral("import QtQuick\nItem { }"))
                         .value(QStringLiteral("isError"))
                         .toBool());
}

TEST_F(QmlWindowTest, ARefusedCloseKeepsTheWindow)
{
    // Regression: the window was deleted even when its QML refused to close.
    const QPointer<QQuickWindow> w = windowOf(open(QStringLiteral(
            "import QtQuick\nWindow { onClosing: (close) => { close.accepted = false } }")));
    ASSERT_FALSE(w.isNull());
    w->close();
    QTest::qWait(50);
    EXPECT_FALSE(w.isNull());
    EXPECT_TRUE(
            text(QStringLiteral("ui_close"), { { QStringLiteral("window"), ObjectTree::idFor(w) } })
                    .startsWith(QStringLiteral("Closed")));
}

TEST_F(QmlWindowTest, EventSourcesAddedLaterReachTheQml)
{
    // Regression: only the sources present when the window opened were followed.
    const QPointer<QQuickWindow> w = windowOf(open(QStringLiteral(
            "import QtQuick\nItem { id: root; objectName: 'lateSink'; property string last\n"
            "  Connections { target: sonde; function onEvent(e) { if (e.source === 'late') "
            "root.last = e.message } } }")));
    ASSERT_FALSE(w.isNull());
    auto *late = new EventSource(QStringLiteral("late"));
    server.addEventSource(late);
    // Open windows look for new sources once a second: keep emitting until one gets through,
    // rather than assume how long that takes on a busy machine.
    QObject *sink = child(w, "lateSink");
    EXPECT_TRUE(waitUntil(
            [&] {
                late->emitEvent(LogLevel::Info, QStringLiteral("added afterwards"));
                return sink->property("last").toString() == QStringLiteral("added afterwards");
            },
            10000));
}
