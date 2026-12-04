// state_diff folds what the objects in an object share with it: a new popup's internals, and
// a change every widget of a window shares with it (the state_diff noise finding, 2026-12-04).

#include "guifixture.h"

#include <sonde/objecttree.h>

#include <QtCore/QJsonArray>
#include <QtWidgets/QCompleter>
#include <QtWidgets/QLineEdit>

using namespace SondeTest;

/// @brief The widget-only fixture, with a snapshot and a diff in one call each.
class StateDiffFolding : public GuiTest
{
protected:
    /// @brief Without the QML window.
    bool withQuick() const override { return false; }

    /// @brief A snapshot of everything; returns its name.
    QString snapshot()
    {
        return call(QStringLiteral("state_snapshot"))
                .value(QStringLiteral("structuredContent"))
                .toObject()
                .value(QStringLiteral("snapshot"))
                .toString();
    }
    /// @brief The diff from @p snap to now: its lines, and @p changes its count.
    QStringList diff(const QString &snap, int *changes)
    {
        const QJsonObject d =
                call(QStringLiteral("state_diff"),
                     { { QStringLiteral("from"), snap }, { QStringLiteral("maxChanges"), 1000 } })
                        .value(QStringLiteral("structuredContent"))
                        .toObject();
        *changes = d.value(QStringLiteral("changes")).toInt();
        QStringList lines;
        for (const auto &l : d.value(QStringLiteral("changeList")).toArray())
            lines << l.toString();
        return lines;
    }
};

TEST_F(StateDiffFolding, APopupIsOneLine)
{
    auto *filter = new QLineEdit(form.get());
    filter->setObjectName(QStringLiteral("filter"));
    QStringList words;
    for (int i = 0; i < 50; ++i)
        words << QStringLiteral("frame.number == %1").arg(i);
    auto *completer = new QCompleter(words, filter);
    filter->setCompleter(completer);
    filter->show();
    const QString snap = snapshot();
    filter->setFocus();
    completer->setCompletionPrefix(QStringLiteral("frame"));
    completer->complete(); // a new popup, with its scroll bars, viewport and delegate
    ASSERT_TRUE(QTest::qWaitForWindowExposed(completer->popup()));

    int changes = 0;
    const QStringList lines = diff(snap, &changes);
    const std::string all = lines.join(u'\n').toStdString();
    // The popup is one line, with its internals counted on it ...
    const QString popup = Sonde::ObjectTree::describeBrief(completer->popup());
    const auto popupLines = lines.filter(popup);
    ASSERT_EQ(popupLines.size(), 1) << all;
    EXPECT_TRUE(popupLines.first().startsWith(QStringLiteral("+ ") + popup
                                              + QStringLiteral(" (new, with ")))
            << all;
    // ... and none of them has a line of its own.
    const auto inside = completer->popup()->findChildren<QObject *>();
    ASSERT_FALSE(inside.isEmpty());
    for (const QObject *o : inside) {
        EXPECT_TRUE(lines.filter(Sonde::ObjectTree::idFor(o) + u' ').isEmpty())
                << Sonde::ObjectTree::describeBrief(o).toStdString() << "\n"
                << all;
    }
    // What differs is still listed, and every change is counted.
    EXPECT_TRUE(lines.contains(QStringLiteral("~ ") + Sonde::ObjectTree::describeBrief(completer)
                               + QStringLiteral(": completionPrefix \"\" -> \"frame\"")))
            << all;
    EXPECT_GE(changes, lines.size() + static_cast<int>(inside.size()));
    EXPECT_TRUE(lines.filter(QStringLiteral("QSingleShotTimer")).isEmpty()) << all;
}

TEST_F(StateDiffFolding, AChangeAWindowSharesIsOneLine)
{
    // Disabling a window disables every widget in it: one line, on the window.
    const QString snap = snapshot();
    form->setEnabled(false);
    int changes = 0;
    const QStringList lines = diff(snap, &changes);
    const std::string all = lines.join(u'\n').toStdString();
    const auto enabled = lines.filter(QStringLiteral(": enabled true -> false"));
    ASSERT_EQ(enabled.size(), 1) << all;
    EXPECT_TRUE(enabled.first().startsWith(
            QStringLiteral("~ ") + Sonde::ObjectTree::describeBrief(form.get())
            + QStringLiteral(": enabled true -> false (the same in ")))
            << all;
    EXPECT_GT(changes, lines.size());
}
