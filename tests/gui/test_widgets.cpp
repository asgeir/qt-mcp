// Sonde::Widgets integration specifics.

#include "guifixture.h"

#include <sonde/guiintegration.h>
#include <sonde/objecttree.h>

using namespace Sonde;
using namespace SondeTest;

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
    const auto where = Gui::objectGeometry(button);
    ASSERT_TRUE(where) << where.error().message.toStdString();
    const auto [w, r] = *where;
    EXPECT_EQ(w, form->windowHandle());
    EXPECT_EQ(r, QRectF(button->mapTo(form.get(), QPoint(0, 0)), QSizeF(button->size())));
    const auto hidden = Gui::objectGeometry(hiddenLabel);
    ASSERT_FALSE(hidden);
    EXPECT_TRUE(hidden.error().message.contains(QStringLiteral("hidden")));

    QWidget unshown;
    EXPECT_FALSE(Gui::objectGeometry(&unshown));

    EXPECT_EQ(Gui::objectAt(form->windowHandle(), r.center()), button);
    EXPECT_EQ(Gui::objectAt(form->windowHandle(), QPointF(1, 1)), form.get()); // layout margin
}

TEST_F(WidgetsTest, GrabRendersTheWidget)
{
    const auto grabbed = Gui::grabWindow(form->windowHandle());
    ASSERT_TRUE(grabbed) << grabbed.error().message.toStdString();
    const QImage &img = *grabbed;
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
