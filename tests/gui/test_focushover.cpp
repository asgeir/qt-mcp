// Focus followed to where it really is, focus events, and hover in the pointer tools'
// replies (design 0053).

#include "guifixture.h"

#include <sonde/objecttree.h>

#include <QtCore/QJsonArray>
#include <QtGui/QPainter>
#include <QtQml/QQmlComponent>
#include <QtQuick/QQuickItem>
#include <QtWidgets/QGraphicsProxyWidget>
#include <QtWidgets/QGraphicsScene>
#include <QtWidgets/QGraphicsView>
#include <QtWidgets/QLineEdit>

#include <memory>

using namespace Sonde;
using namespace SondeTest;

namespace {

/// @brief An item that reacts to hover, as a map label would.
class HoverSpot : public QGraphicsItem
{
public:
    HoverSpot() { setAcceptHoverEvents(true); }
    /// @brief A 30 x 30 square around its position.
    QRectF boundingRect() const override { return { -15, -15, 30, 30 }; }
    /// @brief Draws it.
    void paint(QPainter *painter, const QStyleOptionGraphicsItem * /*option*/,
               QWidget * /*widget*/) override
    {
        painter->drawRect(boundingRect());
    }
};

/// @brief A view of a scene with two proxied line edits and an item that reacts to hover.
class FocusHoverTest : public GuiTest
{
protected:
    /// @brief Builds and shows the scene, and makes its window the active one.
    void SetUp() override
    {
        GuiTest::SetUp();
        scene = std::make_unique<QGraphicsScene>(0, 0, 400, 300);
        first = new QLineEdit;
        first->setObjectName(QStringLiteral("firstEditor"));
        scene->addWidget(first)->setPos(20, 20);
        second = new QLineEdit;
        second->setObjectName(QStringLiteral("secondEditor"));
        scene->addWidget(second)->setPos(20, 80);
        spot = new HoverSpot;
        spot->setPos(300, 200);
        spot->setToolTip(QStringLiteral("spot"));
        scene->addItem(spot);
        view = std::make_unique<QGraphicsView>(scene.get());
        view->setObjectName(QStringLiteral("focusView"));
        view->setWindowTitle(QStringLiteral("Focus View"));
        view->resize(450, 350);
        view->show();
        ASSERT_TRUE(QTest::qWaitForWindowExposed(view.get()));
        view->activateWindow();
        ASSERT_TRUE(QTest::qWaitForWindowActive(view.get()));
    }
    /// @brief Destroys the view before the scene, and both before the server.
    void TearDown() override
    {
        view.reset();
        scene.reset();
        GuiTest::TearDown();
    }
    /// @brief The `focus` events so far, as event_read gives them.
    QString focusEvents()
    {
        return text(QStringLiteral("event_read"),
                    { { QStringLiteral("sources"), QJsonArray{ QStringLiteral("focus") } } });
    }
    /// @brief Window coordinates of scene point @p p.
    QPoint inWindow(const QPointF &p) const
    {
        return view->viewport()->mapTo(view.get(), view->mapFromScene(p));
    }

    std::unique_ptr<QGraphicsScene> scene; ///< The scene.
    std::unique_ptr<QGraphicsView> view; ///< Its view, a window of its own.
    QLineEdit *first = nullptr; ///< "firstEditor", in a proxy.
    QLineEdit *second = nullptr; ///< "secondEditor", in a proxy.
    HoverSpot *spot = nullptr; ///< Reacts to hover.
};

} // namespace

TEST_F(FocusHoverTest, FocusIsFollowedThroughTheSceneAndTheProxy)
{
    const QString clicked = text(QStringLiteral("input_click"),
                                 { { QStringLiteral("object"), QStringLiteral("firstEditor") },
                                   { QStringLiteral("settleMs"), 50 } });
    ASSERT_TRUE(first->hasFocus()) << clicked.toStdString();
    // The keyboard tools' reply names the editor, not the view, and how focus got there.
    const QString typed =
            text(QStringLiteral("input_text"), { { QStringLiteral("text"), QStringLiteral("x") } });
    EXPECT_EQ(first->text(), QStringLiteral("x")) << typed.toStdString();
    EXPECT_TRUE(typed.contains(QStringLiteral("Focus: ") + ObjectTree::describe(first)))
            << typed.toStdString();
    EXPECT_TRUE(typed.contains(QStringLiteral("the scene's focus item, in ")
                               + ObjectTree::describeBrief(view.get())))
            << typed.toStdString();

    // app_info: focusObject as Qt reports it, and focus, deepest first.
    const QJsonObject info =
            call(QStringLiteral("app_info")).value(QStringLiteral("structuredContent")).toObject();
    const QJsonArray focus = info.value(QStringLiteral("focus")).toArray();
    ASSERT_GE(focus.size(), 3) << QJsonDocument(info).toJson().toStdString();
    EXPECT_EQ(focus.at(0).toObject().value(QStringLiteral("object")).toString(),
              ObjectTree::describe(first));
    EXPECT_EQ(focus.last().toObject().value(QStringLiteral("object")).toString(),
              info.value(QStringLiteral("focusObject")).toString());
}

TEST_F(FocusHoverTest, EachFocusChangeIsAnEventWithItsReason)
{
    text(QStringLiteral("input_click"),
         { { QStringLiteral("object"), QStringLiteral("firstEditor") },
           { QStringLiteral("settleMs"), 50 } });
    text(QStringLiteral("input_click"),
         { { QStringLiteral("object"), QStringLiteral("secondEditor") },
           { QStringLiteral("settleMs"), 50 } });
    ASSERT_TRUE(second->hasFocus());
    QString events = focusEvents();
    EXPECT_TRUE(events.contains(ObjectTree::describe(second)
                                + QStringLiteral(" (MouseFocusReason), from ")
                                + ObjectTree::describeBrief(first)))
            << events.toStdString();

    // Another window takes activation: focus leaves the editor, and that is an event too.
    form->activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(form.get()));
    QTest::qWait(50);
    events = focusEvents();
    EXPECT_TRUE(events.contains(QStringLiteral("(ActiveWindowFocusReason), from ")
                                + ObjectTree::describeBrief(second)))
            << events.toStdString();
}

TEST_F(FocusHoverTest, ThePointerToolsSayWhatTheyEnteredAndLeft)
{
    const QPoint on = inWindow(spot->scenePos());
    const QPoint off = inWindow(QPointF(200, 250));
    text(QStringLiteral("input_move"),
         { { QStringLiteral("window"), QStringLiteral("Focus View") },
           { QStringLiteral("x"), off.x() },
           { QStringLiteral("y"), off.y() } });
    QString t = text(QStringLiteral("input_move"),
                     { { QStringLiteral("window"), QStringLiteral("Focus View") },
                       { QStringLiteral("x"), on.x() },
                       { QStringLiteral("y"), on.y() } });
    const auto spotObject = ObjectTree::find(QStringLiteral("QGraphicsItem[toolTip=spot]"));
    ASSERT_TRUE(spotObject);
    EXPECT_TRUE(
            t.contains(QStringLiteral("Hover: entered ") + ObjectTree::describeBrief(*spotObject)))
            << t.toStdString();
    t = text(QStringLiteral("input_move"),
             { { QStringLiteral("window"), QStringLiteral("Focus View") },
               { QStringLiteral("x"), off.x() },
               { QStringLiteral("y"), off.y() } });
    EXPECT_TRUE(t.contains(QStringLiteral("Hover: left ") + ObjectTree::describeBrief(*spotObject)))
            << t.toStdString();
    // A move that changes nothing says nothing about hover.
    t = text(QStringLiteral("input_move"),
             { { QStringLiteral("window"), QStringLiteral("Focus View") },
               { QStringLiteral("x"), off.x() + 2 },
               { QStringLiteral("y"), off.y() } });
    EXPECT_FALSE(t.contains(QStringLiteral("Hover:"))) << t.toStdString();
}

TEST_F(GuiTest, AQuickItemWithAHoverHandlerIsEntered)
{
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        Window {
            title: "Hover Window"
            width: 300; height: 200; visible: true
            Rectangle {
                objectName: "hoverBox"
                x: 100; y: 50; width: 80; height: 80
                HoverHandler { }
            }
        }
    )",
                      QUrl());
    const std::unique_ptr<QObject> window(component.create());
    ASSERT_TRUE(window) << component.errorString().toStdString();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(qobject_cast<QWindow *>(window.get())));
    text(QStringLiteral("input_move"),
         { { QStringLiteral("window"), QStringLiteral("Hover Window") },
           { QStringLiteral("x"), 20 },
           { QStringLiteral("y"), 20 } });
    const QString t = text(QStringLiteral("input_move"),
                           { { QStringLiteral("object"), QStringLiteral("hoverBox") } });
    EXPECT_TRUE(t.contains(QStringLiteral("Hover: entered "))
                && t.contains(QStringLiteral("hoverBox")))
            << t.toStdString();
}
