// model_read / model_locate.

#include "guifixture.h"

#include <sonde/objecttree.h>

#include <QtCore/QStringListModel>
#include <QtGui/QStandardItemModel>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QHeaderView>
#include <QtWidgets/QTableView>
#include <QtWidgets/QTreeView>

using namespace Sonde;
using namespace SondeTest;

namespace {

/// @brief GuiTest plus a table, a tree and a combo box in their own window.
class ModelTest : public GuiTest
{
protected:
    /// @brief Builds the models and views.
    void SetUp() override
    {
        GuiTest::SetUp();
        page = std::make_unique<QWidget>();
        page->setObjectName(QStringLiteral("modelPage"));
        page->setWindowTitle(QStringLiteral("Model Window"));
        auto *layout = new QVBoxLayout(page.get());

        table = new QStandardItemModel(100, 3, page.get());
        table->setObjectName(QStringLiteral("tableModel"));
        table->setHorizontalHeaderLabels(
                { QStringLiteral("Name"), QStringLiteral("Qty"), QStringLiteral("Note") });
        for (int r = 0; r < 100; ++r) {
            auto *nameItem = new QStandardItem(QStringLiteral("row %1").arg(r));
            nameItem->setCheckable(true);
            nameItem->setCheckState(r % 2 ? Qt::Checked : Qt::Unchecked);
            nameItem->setToolTip(QStringLiteral("tip %1").arg(r));
            table->setItem(r, 0, nameItem);
            table->setItem(r, 1, new QStandardItem(QString::number(r * 10)));
            table->setItem(r, 2,
                           new QStandardItem(r == 42 ? QStringLiteral("the answer") : QString()));
        }
        tableView = new QTableView;
        tableView->setObjectName(QStringLiteral("tableView"));
        tableView->setModel(table);

        tree = new QStandardItemModel(page.get());
        for (int r = 0; r < 3; ++r) {
            auto *top = new QStandardItem(QStringLiteral("folder %1").arg(r));
            for (int c = 0; c < r; ++c)
                top->appendRow(new QStandardItem(QStringLiteral("file %1.%2").arg(r).arg(c)));
            tree->appendRow(top);
        }
        treeView = new QTreeView;
        treeView->setObjectName(QStringLiteral("treeView"));
        treeView->setModel(tree);

        combo = new QComboBox;
        combo->setObjectName(QStringLiteral("combo"));
        combo->addItems(
                { QStringLiteral("small"), QStringLiteral("medium"), QStringLiteral("large") });

        for (QWidget *w : std::initializer_list<QWidget *>{ tableView, treeView, combo })
            layout->addWidget(w);
        page->resize(400, 400);
        page->move(500, 300);
        page->show();
        ASSERT_TRUE(QTest::qWaitForWindowExposed(page.get()));
    }

    /// @brief Destroys the window before the fixture's.
    void TearDown() override
    {
        page.reset();
        GuiTest::TearDown();
    }

    /// @brief The structured content of a tool's result.
    QJsonObject structured(const QString &tool, const QJsonObject &args)
    {
        return call(tool, args).value(QStringLiteral("structuredContent")).toObject();
    }

    std::unique_ptr<QWidget> page; ///< The window holding the views.
    QStandardItemModel *table = nullptr; ///< 100 x 3, checkable first column, tool tips.
    QTableView *tableView = nullptr; ///< Shows table.
    QStandardItemModel *tree = nullptr; ///< folder 0..2, folder r has r children.
    QTreeView *treeView = nullptr; ///< Shows tree.
    QComboBox *combo = nullptr; ///< small, medium, large.
};

} // namespace

TEST_F(ModelTest, ReadsATableThroughItsView)
{
    const QString t = text(QStringLiteral("model_read"),
                           { { QStringLiteral("object"), QStringLiteral("tableView") },
                             { QStringLiteral("rows"), 3 } });
    EXPECT_TRUE(t.contains(QStringLiteral("100 row(s) x 3 column(s), shown by")))
            << t.toStdString();
    EXPECT_TRUE(t.contains(QStringLiteral("columns: Name | Qty | Note"))) << t.toStdString();
    EXPECT_TRUE(t.contains(QStringLiteral("2: row 2 | 20 | "))) << t.toStdString();
    EXPECT_TRUE(t.contains(QStringLiteral("... more rows"))) << t.toStdString();

    const QJsonObject page2 =
            structured(QStringLiteral("model_read"),
                       { { QStringLiteral("object"), QStringLiteral("tableView") },
                         { QStringLiteral("row"), 95 },
                         { QStringLiteral("rows"), 10 } });
    EXPECT_EQ(page2.value(QStringLiteral("rows")).toArray().size(), 5);
    EXPECT_FALSE(page2.value(QStringLiteral("more")).toBool());
    EXPECT_EQ(page2.value(QStringLiteral("rowCount")).toInt(), 100);
}

TEST_F(ModelTest, FindAndRoles)
{
    const QString found = text(QStringLiteral("model_read"),
                               { { QStringLiteral("object"), QStringLiteral("tableView") },
                                 { QStringLiteral("find"), QStringLiteral("ANSWER") } });
    EXPECT_TRUE(found.contains(QStringLiteral("42: row 42 | 420 | the answer")))
            << found.toStdString();
    EXPECT_FALSE(found.contains(QStringLiteral("41:"))) << found.toStdString();
    EXPECT_TRUE(text(QStringLiteral("model_read"),
                     { { QStringLiteral("object"), QStringLiteral("tableView") },
                       { QStringLiteral("find"), QStringLiteral("zzz") } })
                        .contains(QStringLiteral("(no row matches)")));

    const QJsonObject r = structured(
            QStringLiteral("model_read"),
            { { QStringLiteral("object"), QStringLiteral("tableModel") }, // the model itself
              { QStringLiteral("rows"), 2 },
              { QStringLiteral("roles"),
                QJsonArray{ QStringLiteral("display"), QStringLiteral("checkState"),
                            QStringLiteral("toolTip") } } });
    const QJsonObject cell = r.value(QStringLiteral("rows"))
                                     .toArray()
                                     .at(1)
                                     .toObject()
                                     .value(QStringLiteral("cells"))
                                     .toArray()
                                     .at(0)
                                     .toObject();
    EXPECT_EQ(cell.value(QStringLiteral("checkState")).toString(), QStringLiteral("checked"));
    EXPECT_EQ(cell.value(QStringLiteral("toolTip")).toString(), QStringLiteral("tip 1"));

    const QString bad =
            text(QStringLiteral("model_read"),
                 { { QStringLiteral("object"), QStringLiteral("tableView") },
                   { QStringLiteral("roles"), QJsonArray{ QStringLiteral("colour") } } });
    EXPECT_TRUE(bad.contains(QStringLiteral("Unknown role 'colour'"))) << bad.toStdString();
    EXPECT_TRUE(bad.contains(QStringLiteral("checkState"))) << bad.toStdString();
}

TEST_F(ModelTest, TreesByParentPath)
{
    const QString top = text(QStringLiteral("model_read"),
                             { { QStringLiteral("object"), QStringLiteral("treeView") } });
    EXPECT_TRUE(top.contains(QStringLiteral("2: folder 2  [+2 child rows]"))) << top.toStdString();
    EXPECT_FALSE(top.contains(QStringLiteral("0: folder 0  [+"))) << top.toStdString();
    const QString kids = text(QStringLiteral("model_read"),
                              { { QStringLiteral("object"), QStringLiteral("treeView") },
                                { QStringLiteral("parent"), QJsonArray{ 2 } } });
    EXPECT_TRUE(kids.contains(QStringLiteral("1: file 2.1"))) << kids.toStdString();
    EXPECT_TRUE(text(QStringLiteral("model_read"),
                     { { QStringLiteral("object"), QStringLiteral("treeView") },
                       { QStringLiteral("parent"), QJsonArray{ 7 } } })
                        .contains(QStringLiteral("row 7 doesn't exist")));
}

namespace {

/// @brief A flat model that ignores the parent it is asked about, as Wireshark's packet list
/// does: every row seems to have the model's rows as its children.
class ParentBlindModel : public QAbstractItemModel
{
public:
    using QAbstractItemModel::QAbstractItemModel;
    /// @brief Five rows, whatever the parent.
    int rowCount(const QModelIndex & /*parent*/) const override { return 5; }
    /// @brief One column.
    int columnCount(const QModelIndex & /*parent*/) const override { return 1; }
    /// @brief An index for (row, column), whatever the parent.
    QModelIndex index(int row, int column, const QModelIndex & /*parent*/) const override
    {
        return createIndex(row, column);
    }
    /// @brief Every index is at the top.
    QModelIndex parent(const QModelIndex & /*child*/) const override { return { }; }
    /// @brief "packet N".
    QVariant data(const QModelIndex &index, int role) const override
    {
        return role == Qt::DisplayRole ? QVariant(QStringLiteral("packet %1").arg(index.row()))
                                       : QVariant();
    }
};

} // namespace

TEST_F(ModelTest, FlatModelsThatIgnoreTheirParentHaveNoChildren)
{
    auto *blind = new ParentBlindModel(page.get());
    auto *view = new QTreeView(page.get());
    view->setObjectName(QStringLiteral("packetView"));
    view->setModel(blind);
    const QString t = text(QStringLiteral("model_read"),
                           { { QStringLiteral("object"), QStringLiteral("packetView") } });
    EXPECT_TRUE(t.contains(QStringLiteral("4: packet 4"))) << t.toStdString();
    EXPECT_FALSE(t.contains(QStringLiteral("child rows"))) << t.toStdString();
    const QJsonObject s =
            structured(QStringLiteral("model_read"),
                       { { QStringLiteral("object"), QStringLiteral("packetView") } });
    for (const auto &row : s.value(QStringLiteral("rows")).toArray())
        EXPECT_FALSE(row.toObject().contains(QStringLiteral("children")));
}

TEST_F(ModelTest, ClickReportNamesTheViewAViewportBelongsTo)
{
    tableView->horizontalHeader()->setObjectName(QStringLiteral("tableHeader"));
    const QString t = text(QStringLiteral("input_click"),
                           { { QStringLiteral("object"), QStringLiteral("tableHeader") },
                             { QStringLiteral("settleMs"), 0 } });
    EXPECT_TRUE(t.contains(QStringLiteral("qt_scrollarea_viewport of ")
                           + ObjectTree::describeBrief(tableView->horizontalHeader())))
            << t.toStdString();
}

TEST_F(ModelTest, ComboBoxesAndNonModels)
{
    EXPECT_TRUE(text(QStringLiteral("model_read"),
                     { { QStringLiteral("object"), QStringLiteral("combo") } })
                        .contains(QStringLiteral("2: large")));
    EXPECT_TRUE(text(QStringLiteral("model_read"),
                     { { QStringLiteral("object"), QStringLiteral("button") } })
                        .contains(QStringLiteral("is not an item model")));
    EXPECT_TRUE(fails(QStringLiteral("model_read"),
                      { { QStringLiteral("object"), QStringLiteral("nobody") } }));
}

TEST_F(ModelTest, LocateScrollsAndClicks)
{
    // Row 90 is far below the visible part.
    EXPECT_TRUE(fails(QStringLiteral("model_locate"),
                      { { QStringLiteral("object"), QStringLiteral("tableView") },
                        { QStringLiteral("row"), 90 },
                        { QStringLiteral("scroll"), false } }));
    const QJsonObject cell = structured(QStringLiteral("model_locate"),
                                        { { QStringLiteral("object"), QStringLiteral("tableView") },
                                          { QStringLiteral("row"), 90 },
                                          { QStringLiteral("column"), 1 } });
    ASSERT_TRUE(cell.contains(QStringLiteral("centerX")))
            << QJsonDocument(cell).toJson().toStdString();
    EXPECT_EQ(cell.value(QStringLiteral("window")).toString(),
              ObjectTree::idFor(page->windowHandle()));

    text(QStringLiteral("input_click"),
         { { QStringLiteral("window"), cell.value(QStringLiteral("window")) },
           { QStringLiteral("x"), cell.value(QStringLiteral("centerX")) },
           { QStringLiteral("y"), cell.value(QStringLiteral("centerY")) } });
    EXPECT_EQ(tableView->currentIndex(), table->index(90, 1));

    EXPECT_TRUE(text(QStringLiteral("model_locate"),
                     { { QStringLiteral("object"), QStringLiteral("tableView") },
                       { QStringLiteral("row"), 500 } })
                        .contains(QStringLiteral("There is no cell")));
    EXPECT_TRUE(text(QStringLiteral("model_locate"),
                     { { QStringLiteral("object"), QStringLiteral("tableModel") },
                       { QStringLiteral("row"), 1 } })
                        .contains(QStringLiteral("give the view")));
    // A child row of a collapsed tree item is not shown.
    EXPECT_TRUE(fails(QStringLiteral("model_locate"),
                      { { QStringLiteral("object"), QStringLiteral("treeView") },
                        { QStringLiteral("parent"), QJsonArray{ 2 } },
                        { QStringLiteral("row"), 0 },
                        { QStringLiteral("scroll"), false } }));
}

TEST_F(GuiTest, QuickViewsWithCppModels)
{
    QStringListModel names(
            { QStringLiteral("alpha"), QStringLiteral("beta"), QStringLiteral("gamma") });
    QStandardItemModel grid(2, 2);
    grid.setItemRoleNames({ { Qt::DisplayRole, "display" }, { Qt::UserRole + 1, "price" } });
    for (int r = 0; r < 2; ++r) {
        for (int c = 0; c < 2; ++c) {
            auto *item = new QStandardItem(QStringLiteral("%1,%2").arg(r).arg(c));
            item->setData(r * 10 + c, Qt::UserRole + 1);
            grid.setItem(r, c, item);
        }
    }
    QQmlComponent component(&engine);
    component.setData(
            "import QtQuick\nItem { width: 300; height: 200\n"
            "  ListView { objectName: 'qlist'; width: 100; height: 200\n"
            "    delegate: Text { required property string display; text: display; height: 20 } }\n"
            "  TableView { objectName: 'qtable'; x: 120; width: 180; height: 200\n"
            "    delegate: Rectangle { implicitWidth: 60; implicitHeight: 20 } } }",
            QUrl());
    const std::unique_ptr<QObject> root(component.create());
    ASSERT_TRUE(root) << component.errorString().toStdString();
    auto *item = qobject_cast<QQuickItem *>(root.get());
    item->setParentItem(quick->contentItem());
    auto *qlist = item->findChild<QObject *>(QStringLiteral("qlist"));
    auto *qtable = item->findChild<QObject *>(QStringLiteral("qtable"));
    qlist->setProperty("model", QVariant::fromValue<QObject *>(&names));
    qtable->setProperty("model", QVariant::fromValue<QObject *>(&grid));
    // No wait for the views to create their delegates: the tools must not need one.

    EXPECT_TRUE(text(QStringLiteral("model_read"),
                     { { QStringLiteral("object"), QStringLiteral("qlist") } })
                        .contains(QStringLiteral("1: beta")));
    const QString t = text(QStringLiteral("model_read"),
                           { { QStringLiteral("object"), QStringLiteral("qtable") } });
    EXPECT_TRUE(t.contains(QStringLiteral("display=1,1 price=11")))
            << t.toStdString(); // the model's own role too

    const QJsonObject inList = call(QStringLiteral("model_locate"),
                                    { { QStringLiteral("object"), QStringLiteral("qlist") },
                                      { QStringLiteral("row"), 2 } })
                                       .value(QStringLiteral("structuredContent"))
                                       .toObject();
    EXPECT_EQ(inList.value(QStringLiteral("y")).toDouble(), 40); // third 20-pixel delegate
    const QJsonObject inTable = call(QStringLiteral("model_locate"),
                                     { { QStringLiteral("object"), QStringLiteral("qtable") },
                                       { QStringLiteral("row"), 1 },
                                       { QStringLiteral("column"), 1 } })
                                        .value(QStringLiteral("structuredContent"))
                                        .toObject();
    EXPECT_EQ(inTable.value(QStringLiteral("x")).toDouble(), 180); // 120 + one 60-pixel column
    EXPECT_EQ(inTable.value(QStringLiteral("y")).toDouble(), 20);
}

TEST_F(GuiTest, QuickTableViewScrollsRowsIntoView)
{
    // Regression: TableView's "Contain" is 0x2000, not ListView's 4 (which is AlignHCenter there).
    QStandardItemModel rows(100, 2);
    for (int r = 0; r < 100; ++r) {
        for (int c = 0; c < 2; ++c)
            rows.setItem(r, c, new QStandardItem(QStringLiteral("%1,%2").arg(r).arg(c)));
    }
    QQmlComponent component(&engine);
    component.setData(
            "import QtQuick\nTableView { objectName: 'tall'; width: 120; height: 100; clip: true\n"
            "  delegate: Rectangle { implicitWidth: 60; implicitHeight: 20 } }",
            QUrl());
    const std::unique_ptr<QObject> view(component.create());
    ASSERT_TRUE(view) << component.errorString().toStdString();
    qobject_cast<QQuickItem *>(view.get())->setParentItem(quick->contentItem());
    view->setProperty("model", QVariant::fromValue<QObject *>(&rows));
    // No wait: the view has not laid out its new model yet, and model_locate must cope with
    // that (an agent can ask right after the model changes). A fixed wait here hid that, and
    // made the test fail now and then on slow machines.

    const QJsonObject r = call(QStringLiteral("model_locate"),
                               { { QStringLiteral("object"), QStringLiteral("tall") },
                                 { QStringLiteral("row"), 80 } });
    ASSERT_FALSE(r.value(QStringLiteral("isError")).toBool()) << resultText(r).toStdString();
    const double y = r.value(QStringLiteral("structuredContent"))
                             .toObject()
                             .value(QStringLiteral("y"))
                             .toDouble();
    EXPECT_GE(y, 0);
    EXPECT_LE(y, 80); // inside the 100-pixel view, not 1600 pixels down
}
