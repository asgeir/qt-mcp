/// @file main.cpp
/// @brief "Parts Bin": a small Qt Widgets inventory, used by the walkthrough in
///        notes/examples/widgets-to-qml.md, where an agent writes a matching
///        QML front end for it while it runs.

// The application keeps its data in a model (Inventory) that knows nothing
// about widgets, so a QML window can bind to the same object. One rule is
// deliberately left in the widget code: which parts are low on stock. The
// walkthrough shows what a port runs into because of that. Run it with:
//
//   SONDE_HTTP=8799 build/examples/parts-bin/parts-bin

#include <sonde/guitools.h>
#include <sonde/qmltools.h>
#include <sonde/server.h>
#include <sonde/widgetsintegration.h>

#include <QtCore/QAbstractTableModel>
#include <QtCore/QList>
#include <QtCore/QLocale>
#include <QtCore/QSortFilterProxyModel>
#include <QtGui/QPainter>
#include <QtWidgets/QApplication>
#include <QtWidgets/QDoubleSpinBox>
#include <QtWidgets/QFormLayout>
#include <QtWidgets/QGroupBox>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QHeaderView>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QMainWindow>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QStatusBar>
#include <QtWidgets/QStyledItemDelegate>
#include <QtWidgets/QTableView>
#include <QtWidgets/QVBoxLayout>

#include <iterator>

/// @brief One kind of part in the bin.
struct Part
{
    QString sku; ///< Stock-keeping unit, unique.
    QString name; ///< What it is.
    int quantity = 0; ///< How many are in stock.
    double price = 0; ///< Price of one, in dollars.
};

/// @brief The inventory: one row per part, with totals. Knows nothing about widgets.
class Inventory : public QAbstractTableModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int totalQuantity READ totalQuantity NOTIFY totalsChanged)
    Q_PROPERTY(double totalValue READ totalValue NOTIFY totalsChanged)

public:
    /// @brief The columns the table shows.
    enum Column { SkuColumn, NameColumn, QuantityColumn, PriceColumn, ValueColumn, ColumnCount };
    /// @brief The roles a QML view uses, the same in every column.
    enum Role { SkuRole = Qt::UserRole + 1, NameRole, QuantityRole, PriceRole, ValueRole };
    Q_ENUM(Role)

    /// @brief An inventory holding @p parts.
    explicit Inventory(QList<Part> parts, QObject *parent = nullptr)
        : QAbstractTableModel(parent), m_parts(std::move(parts))
    {
        setObjectName(QStringLiteral("inventory"));
    }

    /// @brief How many kinds of part there are.
    int count() const { return static_cast<int>(m_parts.size()); }
    /// @brief How many pieces there are, of every kind.
    int totalQuantity() const
    {
        int total = 0;
        for (const Part &p : m_parts)
            total += p.quantity;
        return total;
    }
    /// @brief What the whole stock is worth, in dollars.
    double totalValue() const
    {
        double total = 0;
        for (const Part &p : m_parts)
            total += p.quantity * p.price;
        return total;
    }

    /// @brief See QAbstractItemModel.
    int rowCount(const QModelIndex &parent = { }) const override
    {
        return parent.isValid() ? 0 : count();
    }
    /// @brief See QAbstractItemModel.
    int columnCount(const QModelIndex &parent = { }) const override
    {
        return parent.isValid() ? 0 : ColumnCount;
    }

    /// @brief See QAbstractItemModel.
    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!checkIndex(index, CheckIndexOption::IndexIsValid))
            return { };
        const Part &p = m_parts.at(index.row());
        switch (role) {
        case SkuRole:
            return p.sku;
        case NameRole:
            return p.name;
        case QuantityRole:
            return p.quantity;
        case PriceRole:
            return p.price;
        case ValueRole:
            return p.quantity * p.price;
        case Qt::TextAlignmentRole:
            return index.column() >= QuantityColumn ? QVariant(Qt::AlignRight | Qt::AlignVCenter)
                                                    : QVariant();
        case Qt::DisplayRole:
            break;
        default:
            return { };
        }
        switch (index.column()) {
        case SkuColumn:
            return p.sku;
        case NameColumn:
            return p.name;
        case QuantityColumn:
            return p.quantity;
        case PriceColumn:
            return money(p.price);
        default:
            return money(p.quantity * p.price);
        }
    }

    /// @brief See QAbstractItemModel.
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override
    {
        if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
            return { };
        static const QStringList titles = { QStringLiteral("SKU"), QStringLiteral("Part"),
                                            QStringLiteral("Qty"), QStringLiteral("Unit price"),
                                            QStringLiteral("Value") };
        return titles.value(section);
    }

    /// @brief See QAbstractItemModel.
    QHash<int, QByteArray> roleNames() const override
    {
        return { { SkuRole, "sku" },
                 { NameRole, "name" },
                 { QuantityRole, "quantity" },
                 { PriceRole, "price" },
                 { ValueRole, "value" } };
    }

    /// @brief Adds a part. @return False if @p sku is empty or already used, or
    ///        @p name is empty.
    Q_INVOKABLE bool addPart(const QString &sku, const QString &name, int quantity, double price)
    {
        if (sku.trimmed().isEmpty() || name.trimmed().isEmpty() || rowOf(sku) >= 0)
            return false;
        const int row = count();
        beginInsertRows({ }, row, row);
        m_parts.append({ sku.trimmed(), name.trimmed(), qMax(0, quantity), qMax(0.0, price) });
        endInsertRows();
        Q_EMIT countChanged();
        Q_EMIT totalsChanged();
        return true;
    }

    /// @brief Adds @p delta to the quantity of @p sku (never below zero).
    /// @return False if there is no such part.
    Q_INVOKABLE bool adjust(const QString &sku, int delta)
    {
        const int row = rowOf(sku);
        if (row < 0)
            return false;
        Part &p = *std::next(m_parts.begin(), row);
        p.quantity = qMax(0, p.quantity + delta);
        Q_EMIT dataChanged(index(row, 0), index(row, ColumnCount - 1));
        Q_EMIT totalsChanged();
        return true;
    }

    /// @brief Removes @p sku. @return False if there is no such part.
    Q_INVOKABLE bool removePart(const QString &sku)
    {
        const int row = rowOf(sku);
        if (row < 0)
            return false;
        beginRemoveRows({ }, row, row);
        m_parts.removeAt(row);
        endRemoveRows();
        Q_EMIT countChanged();
        Q_EMIT totalsChanged();
        return true;
    }

    /// @brief @p dollars as money, "$1,234.50".
    static QString money(double dollars) { return QLocale().toCurrencyString(dollars); }

Q_SIGNALS:
    /// @brief The number of parts changed.
    void countChanged();
    /// @brief A quantity changed, or a part was added or removed.
    void totalsChanged();

private:
    /// @brief The row of @p sku, or -1.
    int rowOf(const QString &sku) const
    {
        for (int row = 0; row < count(); ++row) {
            if (m_parts.at(row).sku == sku)
                return row;
        }
        return -1;
    }

    QList<Part> m_parts; ///< The rows.
};

/// @brief Below this many pieces a part is low on stock.
///
/// Deliberately here, next to the widgets, and not in Inventory: the
/// walkthrough is about what that does to a port.
constexpr int kReorderLevel = 5;

/// @brief Paints rows that are low on stock with a red background.
class LowStockDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    /// @brief See QStyledItemDelegate.
    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        if (index.data(Inventory::QuantityRole).toInt() < kReorderLevel)
            painter->fillRect(option.rect, QColor(0xff, 0xcd, 0xd2));
        QStyledItemDelegate::paint(painter, option, index);
    }
};

/// @brief The main window: the filterable table, buttons for the selected part,
///        a form for a new one, and the totals.
class BinWindow : public QMainWindow
{
public:
    /// @brief Shows @p inventory through @p filter.
    BinWindow(Inventory *inventory, QSortFilterProxyModel *filter)
        : m_inventory(inventory), m_table(new QTableView), m_totals(new QLabel)
    {
        setObjectName(QStringLiteral("binWindow"));
        setWindowTitle(QStringLiteral("Parts Bin"));

        auto *search = new QLineEdit;
        search->setObjectName(QStringLiteral("filterEdit"));
        search->setPlaceholderText(QStringLiteral("Filter by SKU or name"));
        search->setClearButtonEnabled(true);
        connect(search, &QLineEdit::textChanged, filter,
                &QSortFilterProxyModel::setFilterFixedString);

        m_table->setObjectName(QStringLiteral("partsTable"));
        m_table->setModel(filter);
        m_table->setItemDelegate(new LowStockDelegate(m_table));
        m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_table->setSelectionMode(QAbstractItemView::SingleSelection);
        m_table->verticalHeader()->hide();
        m_table->horizontalHeader()->setSectionResizeMode(Inventory::NameColumn,
                                                          QHeaderView::Stretch);
        m_table->setColumnWidth(Inventory::SkuColumn, 80);

        auto *takeOne = button(QStringLiteral("takeOne"), QStringLiteral("Take one"),
                               [this](const QString &sku) { m_inventory->adjust(sku, -1); });
        auto *restock = button(QStringLiteral("restock"), QStringLiteral("Restock +10"),
                               [this](const QString &sku) { m_inventory->adjust(sku, 10); });
        auto *remove = button(QStringLiteral("removePart"), QStringLiteral("Remove"),
                              [this](const QString &sku) { m_inventory->removePart(sku); });
        auto *actions = new QHBoxLayout;
        actions->addWidget(takeOne);
        actions->addWidget(restock);
        actions->addStretch();
        actions->addWidget(remove);

        m_totals->setObjectName(QStringLiteral("totalsLabel"));

        auto *layout = new QVBoxLayout;
        layout->addWidget(search);
        layout->addWidget(m_table);
        layout->addLayout(actions);
        layout->addWidget(addForm());
        layout->addWidget(m_totals);
        auto *central = new QWidget;
        central->setLayout(layout);
        setCentralWidget(central);

        connect(inventory, &Inventory::totalsChanged, this, &BinWindow::updateSummary);
        updateSummary();
        resize(560, 520);
    }

private:
    /// @brief A button that calls @p act with the selected part's SKU, enabled while
    ///        a part is selected.
    template <typename Act>
    QPushButton *button(const QString &name, const QString &text, Act act)
    {
        auto *b = new QPushButton(text);
        b->setObjectName(name);
        b->setEnabled(false);
        connect(b, &QPushButton::clicked, this, [this, act] {
            const QModelIndex current = m_table->currentIndex();
            if (current.isValid())
                act(current.data(Inventory::SkuRole).toString());
        });
        connect(m_table->selectionModel(), &QItemSelectionModel::selectionChanged, b,
                [this, b] { b->setEnabled(m_table->selectionModel()->hasSelection()); });
        return b;
    }

    /// @brief The "New part" form.
    QGroupBox *addForm()
    {
        auto *sku = new QLineEdit;
        sku->setObjectName(QStringLiteral("skuEdit"));
        auto *name = new QLineEdit;
        name->setObjectName(QStringLiteral("nameEdit"));
        auto *quantity = new QSpinBox;
        quantity->setObjectName(QStringLiteral("quantitySpin"));
        quantity->setRange(0, 100000);
        auto *price = new QDoubleSpinBox;
        price->setObjectName(QStringLiteral("priceSpin"));
        price->setRange(0, 100000);
        price->setPrefix(QStringLiteral("$"));
        auto *add = new QPushButton(QStringLiteral("Add part"));
        add->setObjectName(QStringLiteral("addPart"));
        connect(add, &QPushButton::clicked, this, [this, sku, name, quantity, price] {
            const QString added = name->text();
            if (m_inventory->addPart(sku->text(), added, quantity->value(), price->value())) {
                sku->clear();
                name->clear();
                statusBar()->showMessage(QStringLiteral("Added %1").arg(added), 3000);
            } else {
                statusBar()->showMessage(QStringLiteral("A part needs a SKU of its own and a name"),
                                         3000);
            }
        });

        auto *form = new QFormLayout;
        form->addRow(QStringLiteral("SKU:"), sku);
        form->addRow(QStringLiteral("Name:"), name);
        auto *numbers = new QHBoxLayout;
        numbers->addWidget(quantity);
        numbers->addWidget(new QLabel(QStringLiteral("at")));
        numbers->addWidget(price);
        numbers->addStretch();
        numbers->addWidget(add);
        form->addRow(QStringLiteral("Quantity:"), numbers);
        auto *box = new QGroupBox(QStringLiteral("New part"));
        box->setObjectName(QStringLiteral("newPartBox"));
        box->setLayout(form);
        return box;
    }

    /// @brief Shows the totals, and which parts are low on stock in the status bar.
    void updateSummary()
    {
        m_totals->setText(QStringLiteral("%1 parts, %2 pieces, worth %3")
                                  .arg(m_inventory->count())
                                  .arg(m_inventory->totalQuantity())
                                  .arg(Inventory::money(m_inventory->totalValue())));
        QStringList low;
        for (int row = 0; row < m_inventory->rowCount(); ++row) {
            const QModelIndex index = m_inventory->index(row, 0);
            if (index.data(Inventory::QuantityRole).toInt() < kReorderLevel)
                low << index.data(Inventory::SkuRole).toString();
        }
        statusBar()->showMessage(
                low.isEmpty()
                        ? QStringLiteral("Stock is fine")
                        : QStringLiteral("Low on stock: %1").arg(low.join(QStringLiteral(", "))));
    }

    Inventory *m_inventory; ///< The data.
    QTableView *m_table; ///< The parts.
    QLabel *m_totals; ///< Count, pieces and value.
};

/// @brief The parts the bin starts with.
static QList<Part> startingParts()
{
    return {
        { QStringLiteral("R-10K"), QStringLiteral("Resistor 10 kΩ"), 240, 0.02 },
        { QStringLiteral("R-220"), QStringLiteral("Resistor 220 Ω"), 180, 0.02 },
        { QStringLiteral("C-100N"), QStringLiteral("Capacitor 100 nF"), 95, 0.05 },
        { QStringLiteral("C-10U"), QStringLiteral("Capacitor 10 µF"), 3, 0.12 },
        { QStringLiteral("LED-RED"), QStringLiteral("LED, red 5 mm"), 60, 0.08 },
        { QStringLiteral("LED-GRN"), QStringLiteral("LED, green 5 mm"), 4, 0.08 },
        { QStringLiteral("IC-555"), QStringLiteral("NE555 timer"), 12, 0.45 },
        { QStringLiteral("IC-7805"), QStringLiteral("7805 regulator"), 2, 0.60 },
        { QStringLiteral("SW-TACT"), QStringLiteral("Tactile switch"), 35, 0.10 },
        { QStringLiteral("HDR-40"), QStringLiteral("Pin header, 40 way"), 18, 0.30 },
    };
}

/// @brief Starts the bin with the Sonde debug server (SONDE_HTTP / SONDE_LOCAL).
int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("parts-bin"));
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates)); // dollars, "0.50"

    Sonde::Server mcp;
    Sonde::installWidgetsIntegration();
    Sonde::installStandardTools(mcp);
    // ui_open_qml and the templates need Qt Quick, even in a widgets application.
    Sonde::installQmlTools(mcp);
    mcp.listenFromEnvironment();

    // Children of the application, so the agent finds them by objectName.
    auto *inventory = new Inventory(startingParts(), &app);
    auto *filter = new QSortFilterProxyModel(&app);
    filter->setObjectName(QStringLiteral("inventoryFilter"));
    filter->setSourceModel(inventory);
    filter->setFilterKeyColumn(-1);
    filter->setFilterCaseSensitivity(Qt::CaseInsensitive);

    BinWindow window(inventory, filter);
    window.show();
    return QApplication::exec();
}

#include "main.moc"
