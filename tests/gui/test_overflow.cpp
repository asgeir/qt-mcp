// layout_overflow (design 0017): Qt Quick and Qt Widgets.

#include "guifixture.h"

#include <qtmcp/objecttree.h>

#include <QtWidgets/QScrollArea>

using namespace QtMcp;
using namespace QtMcpTest;

namespace {

/// @brief The reply's line that mentions @p name, or an empty string.
QString lineFor(const QString &reply, const QString &name)
{
    const QStringList lines = reply.split(QLatin1Char('\n'));
    for (const QString &l : lines) {
        if (l.contains(QLatin1Char('#') + name + QLatin1Char(':'))
            || l.contains(QLatin1Char('#') + name + QLatin1Char(' ')))
            return l;
    }
    return { };
}

} // namespace

/// @brief A Qt Quick window with one of each kind of overflow.
class QuickOverflowTest : public GuiTest
{
protected:
    /// @brief Builds the window.
    void SetUp() override
    {
        GuiTest::SetUp();
        component = std::make_unique<QQmlComponent>(&engine);
        component->setData(R"(
            import QtQuick
            import QtQuick.Controls
            Window {
                objectName: "overflowWin"; width: 400; height: 300; visible: true
                Pane {
                    objectName: "panel"; x: 10; y: 10; width: 380; height: 280; padding: 0
                    Flow {
                        objectName: "flow"; width: 120
                        Button { text: "Save..." }
                        Rectangle { width: 100; height: 400; color: "blue" }
                    }
                    Item {
                        objectName: "card"; x: 200; y: 0; width: 100; height: 40
                        Rectangle {
                            objectName: "shadow"; anchors.fill: parent; anchors.bottomMargin: -4
                        }
                    }
                    Button {
                        objectName: "insetButton"; x: 200; y: 60; text: "Inset"
                        topInset: -6; bottomInset: -6
                    }
                    Flickable {
                        objectName: "scroller"; x: 200; y: 200; width: 100; height: 50
                        contentWidth: 100; contentHeight: 300
                        Rectangle { objectName: "longContent"; width: 100; height: 300 }
                    }
                    Rectangle {
                        objectName: "clipper"; x: 320; y: 100; width: 60; height: 40; clip: true
                        Text { objectName: "caption"; text: "A long caption"; width: 200 }
                    }
                    Item {
                        objectName: "opener"; x: 10; y: 250; width: 20; height: 20
                        Popup {
                            objectName: "tipPopup"; y: 30; width: 100; height: 100
                        }
                    }
                }
            })",
                           QUrl());
        win.reset(component->create());
        ASSERT_TRUE(win) << component->errorString().toStdString();
        ASSERT_TRUE(QTest::qWaitForWindowExposed(qobject_cast<QWindow *>(win.get())));
    }

    /// @brief Closes the window before the fixture.
    void TearDown() override
    {
        win.reset();
        component.reset();
        GuiTest::TearDown();
    }

    /// @brief layout_overflow on the panel, with @p extra arguments.
    QString overflow(QJsonObject extra = { })
    {
        extra.insert(QStringLiteral("object"), QStringLiteral("panel"));
        return text(QStringLiteral("layout_overflow"), extra);
    }

    std::unique_ptr<QQmlComponent> component; ///< The window's component.
    std::unique_ptr<QObject> win; ///< The window.
};

TEST_F(QuickOverflowTest, ListsTheCausesNotTheirDescendants)
{
    const QString t = overflow();
    const QString flow = lineFor(t, QStringLiteral("flow"));
    EXPECT_TRUE(flow.contains(QStringLiteral("bottom +"))) << t.toStdString();
    EXPECT_TRUE(flow.contains(QStringLiteral("height "))) << t.toStdString();
    EXPECT_TRUE(flow.contains(QStringLiteral("drawn outside"))) << t.toStdString();
    EXPECT_TRUE(flow.contains(QStringLiteral(" descendant(s))"))) << t.toStdString();
    // The tall rectangle is inside the Flow: not a cause.
    EXPECT_FALSE(t.contains(QStringLiteral("QQuickRectangle:"))) << t.toStdString();
    EXPECT_TRUE(t.startsWith(QStringLiteral("2 item(s) overflow"))) << t.toStdString();
}

TEST_F(QuickOverflowTest, NamesClippingAndNegativeMargins)
{
    const QString t = overflow();
    const QString caption = lineFor(t, QStringLiteral("caption"));
    EXPECT_TRUE(caption.contains(QStringLiteral("right +"))) << t.toStdString();
    EXPECT_TRUE(caption.contains(
            QStringLiteral("clipped by ")
            + ObjectTree::describeBrief(win->findChild<QObject *>(QStringLiteral("clipper")))))
            << t.toStdString();

    // Outside its card, not the panel, and the margin is named.
    const QString parentOnly = t.mid(t.indexOf(QStringLiteral("Outside their parent only:")));
    const QString shadow = lineFor(parentOnly, QStringLiteral("shadow"));
    EXPECT_TRUE(shadow.contains(QStringLiteral("bottom +4 px"))) << t.toStdString();
    EXPECT_TRUE(shadow.contains(QStringLiteral("anchors.bottomMargin: -4"))) << t.toStdString();
    EXPECT_TRUE(shadow.contains(QStringLiteral("(decoration?)"))) << t.toStdString();

    // A control's background within its negative insets is by design.
    const auto *inset = win->findChild<QQuickItem *>(QStringLiteral("insetButton"));
    const auto *background = inset->property("background").value<QQuickItem *>();
    ASSERT_NE(background, nullptr);
    ASSERT_LT(background->y(), 0); // it does stick out, so leaving it out is the rule at work
    EXPECT_FALSE(t.contains(QStringLiteral("QQuickRectangle: top"))) << t.toStdString();
    EXPECT_TRUE(lineFor(t, QStringLiteral("insetButton")).isEmpty()) << t.toStdString();
}

TEST_F(QuickOverflowTest, ScrollableContentOnlyWhenAsked)
{
    // The Flickable's content goes 220 px below the panel, but scrolling reaches it.
    EXPECT_FALSE(overflow().contains(QStringLiteral("Reachable by scrolling:")));
    const QString t = overflow({ { QStringLiteral("scrollable"), true } });
    const QString scroller =
            ObjectTree::describeBrief(win->findChild<QObject *>(QStringLiteral("scroller")));
    const QString section = t.mid(t.indexOf(QStringLiteral("Reachable by scrolling:")));
    const QString line = section.section(QLatin1Char('\n'), 1, 1);
    EXPECT_TRUE(line.contains(QStringLiteral("bottom +220 px, inside ") + scroller))
            << t.toStdString();
    EXPECT_TRUE(line.contains(QStringLiteral("drawn outside"))) << t.toStdString(); // no clip
    // What is inside the content is measured against the content, so it isn't listed.
    EXPECT_TRUE(lineFor(t, QStringLiteral("longContent")).isEmpty()) << t.toStdString();
}

TEST_F(QuickOverflowTest, ListsOpenPopupsThatLeaveTheWindow)
{
    EXPECT_FALSE(overflow().contains(QStringLiteral("Open popups:")));
    auto *popup = win->findChild<QObject *>(QStringLiteral("tipPopup"));
    ASSERT_NE(popup, nullptr);
    QMetaObject::invokeMethod(popup, "open");
    ASSERT_TRUE(QTest::qWaitFor([popup] { return popup->property("opened").toBool(); }));
    const QString t = overflow();
    const QString line = lineFor(t, QStringLiteral("tipPopup"));
    EXPECT_TRUE(t.contains(QStringLiteral("Open popups:"))) << t.toStdString();
    EXPECT_TRUE(line.contains(
            QStringLiteral("(from ")
            + ObjectTree::describeBrief(win->findChild<QObject *>(QStringLiteral("opener")))))
            << t.toStdString();
    EXPECT_TRUE(line.contains(QStringLiteral("outside the window"))) << t.toStdString();
}

TEST_F(QuickOverflowTest, LimitsAndErrors)
{
    const QString t = overflow({ { QStringLiteral("maxItems"), 1 } });
    EXPECT_TRUE(t.contains(QStringLiteral("more (raise maxItems)"))) << t.toStdString();
    const QString card = text(QStringLiteral("layout_overflow"),
                              { { QStringLiteral("object"), QStringLiteral("insetButton") } });
    EXPECT_TRUE(card.startsWith(QStringLiteral("Nothing overflows"))) << card.toStdString();
    win->findChild<QQuickItem *>(QStringLiteral("card"))->setVisible(false);
    EXPECT_TRUE(fails(QStringLiteral("layout_overflow"),
                      { { QStringLiteral("object"), QStringLiteral("card") } }));
    EXPECT_TRUE(fails(QStringLiteral("layout_overflow"),
                      { { QStringLiteral("object"), QStringLiteral("nothing-here") } }));
}

TEST_F(GuiTest, WidgetOverflowIsClippedAndScrollAreasScroll)
{
    QWidget panel;
    panel.setObjectName(QStringLiteral("widgetPanel"));
    panel.resize(200, 150);
    auto *label = new QLabel(QStringLiteral("too wide"), &panel);
    label->setObjectName(QStringLiteral("wideLabel"));
    label->setGeometry(150, 10, 100, 20);
    auto *area = new QScrollArea(&panel);
    area->setObjectName(QStringLiteral("area"));
    area->setGeometry(0, 50, 100, 60);
    auto *content = new QWidget;
    content->setObjectName(QStringLiteral("areaContent"));
    content->resize(80, 400);
    area->setWidget(content);
    auto *popup = new QWidget(&panel, Qt::Popup);
    popup->setObjectName(QStringLiteral("widgetPopup"));
    panel.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&panel));

    const QString t = text(QStringLiteral("layout_overflow"),
                           { { QStringLiteral("object"), QStringLiteral("widgetPanel") } });
    const QString wide = lineFor(t, QStringLiteral("wideLabel"));
    EXPECT_TRUE(wide.contains(QStringLiteral("right +50 px"))) << t.toStdString();
    EXPECT_TRUE(wide.contains(QStringLiteral("clipped by ") + ObjectTree::describeBrief(&panel)))
            << t.toStdString();
    // The scroll area's content is larger than its viewport by design.
    EXPECT_TRUE(lineFor(t, QStringLiteral("areaContent")).isEmpty()) << t.toStdString();

    // A popup that runs off the screen.
    const QRect screen = panel.screen()->availableGeometry();
    popup->setGeometry(screen.left() + 10, screen.bottom() - 20, 100, 100);
    popup->show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(popup));
    const QString withPopup = text(QStringLiteral("layout_overflow"),
                                   { { QStringLiteral("object"), QStringLiteral("widgetPanel") } });
    // Window systems may move it back on screen; then there is nothing to report.
    const bool offScreen = popup->frameGeometry().bottom() > screen.bottom();
    EXPECT_EQ(
            lineFor(withPopup, QStringLiteral("widgetPopup")).contains(QStringLiteral("bottom +")),
            offScreen)
            << withPopup.toStdString();
    EXPECT_EQ(withPopup.contains(QStringLiteral("outside the screen")), offScreen)
            << withPopup.toStdString();
    popup->hide();
}
