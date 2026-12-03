// action_list, and finding actions in closed menus.

#include "guifixture.h"

#include <sonde/objecttree.h>

#include <QtGui/QAction>
#include <QtWidgets/QMenu>
#include <QtWidgets/QToolBar>

using namespace Sonde;
using namespace SondeTest;

namespace {

/// @brief GuiTest plus a closed "Edit" menu (with a submenu) and a tool bar on the form.
class ActionTest : public GuiTest
{
protected:
    /// @brief Builds the menu and tool bar.
    void SetUp() override
    {
        GuiTest::SetUp();
        menu = new QMenu(QStringLiteral("&Edit"), form.get());
        undo = menu->addAction(QStringLiteral("&Undo"));
        undo->setObjectName(QStringLiteral("undoAction"));
        undo->setShortcut(QKeySequence(QStringLiteral("Ctrl+Z")));
        QObject::connect(undo, &QAction::triggered, [this] { ++undone; });
        menu->addSeparator();
        auto *wrap = menu->addAction(QStringLiteral("Word &wrap"));
        wrap->setCheckable(true);
        wrap->setChecked(true);
        menu->addAction(QStringLiteral("&Paste"))->setEnabled(false);
        menu->addAction(QStringLiteral("Secret"))->setVisible(false);
        QMenu *recent = menu->addMenu(QStringLiteral("&Recent"));
        recent->addAction(QStringLiteral("notes.txt"));
        auto *bar = new QToolBar(form.get());
        bar->setObjectName(QStringLiteral("mainBar"));
        bar->addAction(undo);
    }

    QMenu *menu = nullptr; ///< The closed "Edit" menu.
    QAction *undo = nullptr; ///< "Undo", Ctrl+Z, also on the tool bar.
    int undone = 0; ///< Times undo was triggered.
};

} // namespace

TEST_F(ActionTest, ListsActionsInClosedMenus)
{
    ASSERT_FALSE(menu->isVisible());
    const QString t = text(QStringLiteral("action_list"));
    EXPECT_TRUE(t.contains(
            QStringLiteral("QAction#undoAction \"Undo\"  Ctrl+Z  [Edit, toolbar mainBar]")))
            << t.toStdString();
    EXPECT_TRUE(t.contains(QStringLiteral("\"Word wrap\"  [Edit] (checked)"))) << t.toStdString();
    EXPECT_TRUE(t.contains(QStringLiteral("\"Paste\"  [Edit] (disabled)"))) << t.toStdString();
    EXPECT_TRUE(t.contains(QStringLiteral("\"Secret\"  [Edit] (disabled) (hidden)")))
            << t.toStdString(); // Qt disables hidden actions
    EXPECT_TRUE(t.contains(QStringLiteral("\"notes.txt\"  [Edit > Recent]"))) << t.toStdString();
    EXPECT_FALSE(t.contains(QStringLiteral("\"Recent\"")))
            << t.toStdString(); // the menus' own entries
    EXPECT_FALSE(t.contains(QStringLiteral("\"Edit\""))) << t.toStdString();
    EXPECT_FALSE(t.contains(QStringLiteral("\"\""))) << t.toStdString(); // the separator

    const QJsonObject r = call(QStringLiteral("action_list"),
                               { { QStringLiteral("text"), QStringLiteral("undo") } });
    const QJsonArray undoActions = r.value(QStringLiteral("structuredContent"))
                                           .toObject()
                                           .value(QStringLiteral("actions"))
                                           .toArray();
    ASSERT_EQ(undoActions.size(), 1);
    EXPECT_EQ(undoActions.at(0).toObject().value(QStringLiteral("shortcut")).toString(),
              QStringLiteral("Ctrl+Z"));
    EXPECT_EQ(undoActions.at(0).toObject().value(QStringLiteral("id")).toString(),
              ObjectTree::idFor(undo));
}

TEST_F(ActionTest, TriggeringByIdRunsTheCommand)
{
    const QString t = text(QStringLiteral("object_invoke"),
                           { { QStringLiteral("object"), ObjectTree::idFor(undo) },
                             { QStringLiteral("method"), QStringLiteral("trigger") } });
    EXPECT_TRUE(t.startsWith(QStringLiteral("Invoked"))) << t.toStdString();
    EXPECT_EQ(undone, 1);
}

TEST_F(ActionTest, FiltersByWindowAndText)
{
    EXPECT_TRUE(text(QStringLiteral("action_list"),
                     { { QStringLiteral("window"), QStringLiteral("Form Window") } })
                        .contains(QStringLiteral("Undo")));
    EXPECT_FALSE(text(QStringLiteral("action_list"),
                      { { QStringLiteral("window"), QStringLiteral("Quick Window") } })
                         .contains(QStringLiteral("Undo")));
    EXPECT_TRUE(fails(QStringLiteral("action_list"),
                      { { QStringLiteral("window"), QStringLiteral("no such window") } }));
    EXPECT_TRUE(text(QStringLiteral("action_list"),
                     { { QStringLiteral("text"), QStringLiteral("zzz") } })
                        .startsWith(QStringLiteral("No actions found")));
}

TEST_F(ActionTest, ObjectTreeNamesTheClosedMenuFirst)
{
    const QString t = text(QStringLiteral("object_tree"),
                           { { QStringLiteral("root"), QStringLiteral("form") } });
    const qsizetype note = t.indexOf(QStringLiteral("hidden subtree(s) omitted: "));
    ASSERT_GE(note, 0) << t.toStdString();
    // The closed menu, with its actions, comes before any other hidden subtree.
    EXPECT_TRUE(t.mid(note).contains(QStringLiteral("omitted: ") + ObjectTree::idFor(menu)))
            << t.toStdString();
    EXPECT_TRUE(t.contains(QStringLiteral("QAction"))) << t.toStdString();
    EXPECT_TRUE(text(QStringLiteral("object_tree"),
                     { { QStringLiteral("className"), QStringLiteral("QAction") } })
                        .contains(QStringLiteral("#undoAction")));
}

TEST_F(ActionTest, ObjectTreeFoldsAWindowsActionsIntoOneLine)
{
    for (int i = 0; i < 3; ++i)
        form->addAction(new QAction(QStringLiteral("Window action %1").arg(i), form.get()));
    const QString t = text(QStringLiteral("object_tree"),
                           { { QStringLiteral("root"), QStringLiteral("form") } });
    EXPECT_FALSE(t.contains(QStringLiteral("Window action"))) << t.toStdString();
    EXPECT_TRUE(t.contains(QStringLiteral("\n  3 QAction children: action_list lists them")))
            << t.toStdString();

    // Asked for by class, they are listed.
    const QString actions = text(QStringLiteral("object_tree"),
                                 { { QStringLiteral("root"), QStringLiteral("form") },
                                   { QStringLiteral("className"), QStringLiteral("QAction") } });
    EXPECT_TRUE(actions.contains(QStringLiteral("Window action 1"))) << actions.toStdString();
    EXPECT_FALSE(actions.contains(QStringLiteral("action_list"))) << actions.toStdString();
}

TEST_F(GuiTest, ListsQuickControlsActions)
{
    QQmlComponent component(&engine);
    component.setData("import QtQuick\nimport QtQuick.Controls\n"
                      "Item { Action { objectName: 'refresh'; text: '&Refresh'; shortcut: 'F5' } }",
                      QUrl());
    const std::unique_ptr<QObject> item(component.create());
    if (!item) {
        GTEST_SKIP() << "QtQuick.Controls is not installed: "
                     << component.errorString().toStdString();
    }
    qobject_cast<QQuickItem *>(item.get())->setParentItem(quick->contentItem());
    const QString t = text(QStringLiteral("action_list"),
                           { { QStringLiteral("text"), QStringLiteral("refresh") } });
    EXPECT_TRUE(t.contains(QStringLiteral("#refresh \"Refresh\"  F5"))) << t.toStdString();
}
