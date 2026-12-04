// state_diff folds what the objects in an object share with it: a new popup's internals, and
// a change every widget of a window shares with it (the state_diff noise finding, 2026-12-04).

#include "guifixture.h"

#include <sonde/objecttree.h>

#include <QtCore/QJsonArray>
#include <QtWidgets/QCompleter>
#include <QtWidgets/QLineEdit>

using namespace SondeTest;

TEST_F(GuiTest, StateDiffFoldsWhatAPopupBrings)
{
    auto *filter = new QLineEdit(form.get());
    filter->setObjectName(QStringLiteral("filter"));
    QStringList words;
    for (int i = 0; i < 50; ++i)
        words << QStringLiteral("frame.number == %1").arg(i);
    auto *completer = new QCompleter(words, filter);
    filter->setCompleter(completer);
    filter->show();
    const QString snap = call(QStringLiteral("state_snapshot"))
                                 .value(QStringLiteral("structuredContent"))
                                 .toObject()
                                 .value(QStringLiteral("snapshot"))
                                 .toString();
    filter->setFocus();
    completer->setCompletionPrefix(QStringLiteral("frame"));
    completer->complete(); // a new popup, which takes activation from the form
    ASSERT_TRUE(QTest::qWaitForWindowExposed(completer->popup()));

    const QJsonObject diff =
            call(QStringLiteral("state_diff"),
                 { { QStringLiteral("from"), snap }, { QStringLiteral("maxChanges"), 1000 } })
                    .value(QStringLiteral("structuredContent"))
                    .toObject();
    QStringList lines;
    for (const auto &l : diff.value(QStringLiteral("changeList")).toArray())
        lines << l.toString();
    const std::string all = lines.join(u'\n').toStdString();

    // The popup is one line, its internals counted on it.
    const auto newLines = lines.filter(QStringLiteral(" (new"));
    ASSERT_EQ(newLines.size(), 1) << all;
    EXPECT_TRUE(newLines.first().contains(QStringLiteral("QListView (new, with "))) << all;
    // The form's lost activation is one line, not one per widget.
    const auto active = lines.filter(QStringLiteral("isActiveWindow"));
    ASSERT_EQ(active.size(), 1) << all;
    EXPECT_TRUE(active.first().contains(QStringLiteral("QWidget#form: isActiveWindow true -> false "
                                                       "(the same in ")))
            << all;
    // What differs is still listed, and every change is counted.
    EXPECT_TRUE(lines.contains(QStringLiteral("~ ") + Sonde::ObjectTree::describeBrief(completer)
                               + QStringLiteral(": completionPrefix \"\" -> \"frame\"")))
            << all;
    EXPECT_GT(diff.value(QStringLiteral("changes")).toInt(), lines.size());
    EXPECT_TRUE(lines.filter(QStringLiteral("QSingleShotTimer")).isEmpty()) << all;
}
