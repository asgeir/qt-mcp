// QtMcp::Quick integration specifics.

#include "guifixture.h"

#include <qtmcp/guiintegration.h>
#include <qtmcp/objecttree.h>

using namespace QtMcp;
using namespace QtMcpTest;

TEST_F(GuiTest, QuickVisualTree)
{
    const QObjectList kids = ObjectTree::children(quick.get());
    ASSERT_EQ(kids.size(), 1);
    EXPECT_EQ(kids.constFirst(), quick->contentItem());
    auto *box = quick->findChild<QQuickItem *>(QStringLiteral("box"));
    ASSERT_NE(box, nullptr);
    EXPECT_TRUE(ObjectTree::children(box).contains(
            quick->findChild<QQuickItem *>(QStringLiteral("boxArea"))));
    EXPECT_EQ(ObjectTree::find(QStringLiteral("quickWin/boxArea")),
              quick->findChild<QObject *>(QStringLiteral("boxArea")));

    const QString t = text(QStringLiteral("object_tree"),
                           { { QStringLiteral("root"), QStringLiteral("quickWin") } });
    EXPECT_TRUE(t.contains(QStringLiteral("#box")));
    const QString tree = t.left(t.indexOf(QStringLiteral("hidden subtree(s) omitted")));
    EXPECT_FALSE(tree.contains(QStringLiteral("#invisible")))
            << t.toStdString(); // only named in the note
}

TEST_F(GuiTest, QuickGeometryAndHitTest)
{
    auto *box = quick->findChild<QQuickItem *>(QStringLiteral("box"));
    QWindow *w = nullptr;
    QRectF r;
    ASSERT_TRUE(Gui::objectGeometry(box, &w, &r));
    EXPECT_EQ(w, quick.get());
    EXPECT_EQ(r, QRectF(10, 10, 100, 50));
    EXPECT_FALSE(Gui::objectGeometry(quick->findChild<QQuickItem *>(QStringLiteral("invisible")),
                                     &w, &r));
    QQuickItem orphan;
    EXPECT_FALSE(Gui::objectGeometry(&orphan, &w, &r));

    EXPECT_EQ(Gui::objectAt(quick.get(), QPointF(20, 20)),
              quick->findChild<QObject *>(QStringLiteral("boxArea")));
    // Transparent items and empty space fall back to the window itself... or the content item.
    QObject *empty = Gui::objectAt(quick.get(), QPointF(270, 170));
    EXPECT_NE(empty, quick->findChild<QObject *>(QStringLiteral("transparent")));
    EXPECT_EQ(Gui::objectAt(quick.get(), QPointF(-5, -5)), quick.get());
    EXPECT_EQ(Gui::objectAt(form->windowHandle(), QPointF(1, 1)), form.get()); // not a Quick window
}

TEST_F(GuiTest, QuickScreenshot)
{
    QString error;
    const QImage img = Gui::grabWindow(quick.get(), &error);
    ASSERT_FALSE(img.isNull()) << error.toStdString();
    const qreal dpr = quick->devicePixelRatio();
    EXPECT_EQ(img.pixelColor(int(20 * dpr), int(20 * dpr)), QColor(Qt::red));

    const QJsonObject r = call(QStringLiteral("screenshot"),
                               { { QStringLiteral("object"), QStringLiteral("box") } });
    EXPECT_FALSE(r.value(QStringLiteral("isError")).toBool());
    EXPECT_TRUE(resultText(r).contains(QStringLiteral("100x50")));
}

TEST_F(GuiTest, QuickClickReportsDelivery)
{
    const QString t = text(QStringLiteral("mouse_click"),
                           { { QStringLiteral("object"), QStringLiteral("boxArea") },
                             { QStringLiteral("settleMs"), 0 } });
    EXPECT_EQ(quick->property("clicks").toInt(), 1);
    EXPECT_TRUE(
            t.contains(QStringLiteral("press: ")
                       + ObjectTree::idFor(quick->findChild<QObject *>(QStringLiteral("boxArea")))))
            << t.toStdString();
    EXPECT_FALSE(t.contains(QStringLiteral("Note:"))) << t.toStdString();
}

TEST_F(GuiTest, QmlEvalAndSourceLines)
{
    QQmlComponent component(&engine);
    component.setData("import QtQuick\nItem { id: root; property int answer: 42\n"
                      "  Rectangle { id: inner; objectName: 'innerRect'; width: 30 } }",
                      QUrl(QStringLiteral("qrc:/test/EvalTest.qml")));
    const std::unique_ptr<QObject> root(component.create());
    ASSERT_TRUE(root) << component.errorString().toStdString();
    qobject_cast<QQuickItem *>(root.get())->setParentItem(quick->contentItem());
    const QJsonObject target{ { QStringLiteral("object"), QStringLiteral("innerRect") } };
    const auto eval = [&](const QString &expression, int timeoutMs = 2000) {
        QJsonObject args = target;
        args.insert(QStringLiteral("expression"), expression);
        args.insert(QStringLiteral("timeoutMs"), timeoutMs);
        return call(QStringLiteral("qml_eval"), args);
    };

    EXPECT_EQ(resultText(eval(QStringLiteral("root.answer + inner.width"))),
              QStringLiteral("= 72"));
    EXPECT_EQ(resultText(eval(QStringLiteral("({a: 1, b: [true]})"))),
              QStringLiteral("= {\"a\":1,\"b\":[true]}"));
    EXPECT_EQ(resultText(eval(QStringLiteral("undefined"))), QStringLiteral("= \"undefined\""));
    const QJsonObject bad = eval(QStringLiteral("nosuch.x"));
    EXPECT_TRUE(bad.value(QStringLiteral("isError")).toBool());
    EXPECT_TRUE(resultText(bad).contains(QStringLiteral("nosuch")))
            << resultText(bad).toStdString();

    // Assignments change the application.
    eval(QStringLiteral("root.answer = 7"));
    EXPECT_EQ(root->property("answer").toInt(), 7);

    // A runaway loop is interrupted, and the engine works afterwards.
    const QJsonObject loop = eval(QStringLiteral("(function() { while (true) {} })()"), 200);
    EXPECT_TRUE(resultText(loop).contains(QStringLiteral("Interrupted after")))
            << resultText(loop).toStdString();
    EXPECT_EQ(resultText(eval(QStringLiteral("1 + 1"))), QStringLiteral("= 2"));

    // Not a QML object.
    EXPECT_TRUE(text(QStringLiteral("qml_eval"),
                     { { QStringLiteral("object"), QStringLiteral("form") },
                       { QStringLiteral("expression"), QStringLiteral("1") } })
                        .contains(QStringLiteral("not created by QML")));

    // object_inspect says where it was declared.
    const QString inspected = text(QStringLiteral("object_inspect"),
                                   { { QStringLiteral("object"), QStringLiteral("innerRect") },
                                     { QStringLiteral("methods"), false } });
    EXPECT_TRUE(inspected.contains(QStringLiteral("qml: qrc:/test/EvalTest.qml, id: inner")))
            << inspected.toStdString();
}
