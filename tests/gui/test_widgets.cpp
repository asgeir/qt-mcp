// QtMcp::Widgets integration specifics.

#include "guifixture.h"

#include <qtmcp/guiintegration.h>
#include <qtmcp/objecttree.h>

using namespace QtMcp;
using namespace QtMcpTest;

namespace {

/// @brief GuiTest without the QML window.
class WidgetsTest : public GuiTest
{
protected:
    /// @brief Skips the Quick window.
    bool withQuick() const override { return false; }
};

} // namespace

TEST_F(WidgetsTest, TopLevelWidgetRepresentsItsWindow)
{
    EXPECT_EQ(Gui::objectForWindow(form->windowHandle()), form.get());
    EXPECT_TRUE(ObjectTree::roots().contains(form.get()));
    EXPECT_FALSE(ObjectTree::roots().contains(form->windowHandle()));
    EXPECT_EQ(Gui::objectForWindow(nullptr), nullptr);
}

TEST_F(WidgetsTest, GeometryAndHitTest)
{
    QWindow *w = nullptr;
    QRectF r;
    ASSERT_TRUE(Gui::objectGeometry(button, &w, &r));
    EXPECT_EQ(w, form->windowHandle());
    EXPECT_EQ(r, QRectF(button->mapTo(form.get(), QPoint(0, 0)), QSizeF(button->size())));
    EXPECT_FALSE(Gui::objectGeometry(hiddenLabel, &w, &r));

    QWidget unshown;
    EXPECT_FALSE(Gui::objectGeometry(&unshown, &w, &r));

    EXPECT_EQ(Gui::objectAt(form->windowHandle(), r.center()), button);
    EXPECT_EQ(Gui::objectAt(form->windowHandle(), QPointF(1, 1)), form.get()); // layout margin
}

TEST_F(WidgetsTest, GrabRendersTheWidget)
{
    QString error;
    const QImage img = Gui::grabWindow(form->windowHandle(), &error);
    ASSERT_FALSE(img.isNull()) << error.toStdString();
    EXPECT_EQ(img.size(), form->size() * form->devicePixelRatio());
}

TEST_F(WidgetsTest, ObjectTreeShowsWidgets)
{
    const QString t = text(QStringLiteral("object_tree"),
                           { { QStringLiteral("root"), QStringLiteral("form") } });
    EXPECT_TRUE(t.contains(QStringLiteral("QPushButton#button text=\"&Press\"")));
    // Hidden widgets are not in the tree, only named in the note at the end.
    const QString tree = t.left(t.indexOf(QStringLiteral("hidden subtree(s) omitted")));
    EXPECT_FALSE(tree.contains(QStringLiteral("hiddenLabel"))) << t.toStdString();
    EXPECT_TRUE(t.contains(QStringLiteral("QLabel#hiddenLabel"))) << t.toStdString();
}
