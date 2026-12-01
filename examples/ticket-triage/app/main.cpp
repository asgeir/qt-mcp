/// @file main.cpp
/// @brief Chores: a small to-do list that keeps its chores in a JSON file.
///
///   chores [--file PATH]
///
/// Run it with Sonde switched on, e.g. SONDE_HTTP=8799 chores, or through
/// `sonde start` with .sonde/config.json.

#include "chorestore.h"

#include <sonde/guitools.h>
#include <sonde/server.h>
#include <sonde/widgetsintegration.h>

#include <QtCore/QCommandLineParser>
#include <QtCore/QDir>
#include <QtCore/QLoggingCategory>
#include <QtCore/QSortFilterProxyModel>
#include <QtCore/QStandardPaths>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListView>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QVBoxLayout>
#include <QtWidgets/QWidget>

Q_LOGGING_CATEGORY(lcUi, "chores.ui")

/// @brief Hides the chores that are done, when asked to.
class OpenChoresFilter : public QSortFilterProxyModel
{
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;

    /// @brief Whether done chores are hidden.
    void setHideDone(bool hide)
    {
        m_hideDone = hide;
        invalidate();
    }

protected:
    /// @brief Accepts every row, or only the open chores while done ones are hidden.
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override
    {
        if (!m_hideDone)
            return true;
        const QModelIndex index = sourceModel()->index(sourceRow, 0, sourceParent);
        return index.data(Qt::CheckStateRole).toInt() != Qt::Checked;
    }

private:
    bool m_hideDone = false; ///< Whether done chores are filtered out.
};

/// @brief The window: a field to add chores, the list, and what acts on it.
class ChoresWindow : public QWidget
{
public:
    /// @brief Builds the window around store.
    explicit ChoresWindow(ChoreStore *store)
        : m_store(store),
          m_filter(new OpenChoresFilter(this)),
          m_newChore(new QLineEdit),
          m_list(new QListView),
          m_openCount(new QLabel)
    {
        setObjectName(QStringLiteral("choresWindow"));
        setWindowTitle(QStringLiteral("Chores"));

        m_newChore->setObjectName(QStringLiteral("newChore"));
        m_newChore->setPlaceholderText(QStringLiteral("New chore"));
        auto *add = new QPushButton(QStringLiteral("Add"));
        add->setObjectName(QStringLiteral("addButton"));
        auto *top = new QHBoxLayout;
        top->addWidget(m_newChore);
        top->addWidget(add);

        m_filter->setSourceModel(m_store);
        m_list->setObjectName(QStringLiteral("choreList"));
        m_list->setModel(m_filter);

        auto *hideDone = new QCheckBox(QStringLiteral("Hide done"));
        hideDone->setObjectName(QStringLiteral("hideDone"));
        m_openCount->setObjectName(QStringLiteral("openCount"));
        auto *remove = new QPushButton(QStringLiteral("Remove"));
        remove->setObjectName(QStringLiteral("removeButton"));
        auto *bottom = new QHBoxLayout;
        bottom->addWidget(hideDone);
        bottom->addStretch();
        bottom->addWidget(m_openCount);
        bottom->addWidget(remove);

        auto *layout = new QVBoxLayout(this);
        layout->addLayout(top);
        layout->addWidget(m_list);
        layout->addLayout(bottom);

        connect(add, &QPushButton::clicked, this, &ChoresWindow::addChore);
        connect(m_newChore, &QLineEdit::returnPressed, this, &ChoresWindow::addChore);
        connect(remove, &QPushButton::clicked, this, &ChoresWindow::removeSelected);
        connect(hideDone, &QCheckBox::toggled, m_filter, &OpenChoresFilter::setHideDone);

        // Save after every change; recount when chores come and go.
        connect(m_store, &QStandardItemModel::itemChanged, this, &ChoresWindow::save);
        connect(m_store, &QAbstractItemModel::rowsInserted, this, &ChoresWindow::changed);
        connect(m_store, &QAbstractItemModel::rowsRemoved, this, &ChoresWindow::changed);

        updateCount();
        resize(320, 360);
    }

private:
    /// @brief Adds the chore typed in the field.
    void addChore()
    {
        const QString title = m_newChore->text().trimmed();
        if (title.isEmpty())
            return;
        m_store->add(title);
        m_newChore->clear();
    }

    /// @brief Removes the chore selected in the list.
    void removeSelected()
    {
        const QModelIndex current = m_list->currentIndex();
        if (!current.isValid())
            return;
        const int id = m_store->idAt(current.row());
        qCInfo(lcUi) << "Remove pressed on" << current.data().toString();
        m_store->remove(id);
    }

    /// @brief Rows were added or removed: count and save.
    void changed()
    {
        updateCount();
        save();
    }

    /// @brief Saves the store.
    void save() { m_store->save(); }

    /// @brief Shows how many chores are still open.
    void updateCount()
    {
        m_openCount->setText(QStringLiteral("%1 open").arg(m_store->openCount()));
    }

    ChoreStore *m_store = nullptr; ///< The chores.
    OpenChoresFilter *m_filter = nullptr; ///< What the list shows of them.
    QLineEdit *m_newChore = nullptr; ///< Where a new chore is typed.
    QListView *m_list = nullptr; ///< The list of chores.
    QLabel *m_openCount = nullptr; ///< "N open".
};

/// @brief Where the chores are kept unless --file says otherwise.
static QString defaultFile()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    return QDir(dir).filePath(QStringLiteral("chores.json"));
}

/// @brief Loads the chores and shows the window, with Sonde listening if SONDE_* says so.
int main(int argc, char **argv)
{
    const QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("chores"));

    QCommandLineParser parser;
    parser.addHelpOption();
    const QCommandLineOption fileOption(QStringLiteral("file"),
                                        QStringLiteral("The JSON file the chores are kept in."),
                                        QStringLiteral("path"));
    parser.addOption(fileOption);
    parser.process(app);

    Sonde::Server mcp;
    Sonde::installWidgetsIntegration();
    Sonde::installStandardTools(mcp);
    mcp.listenFromEnvironment();

    ChoreStore store(parser.isSet(fileOption) ? parser.value(fileOption) : defaultFile());
    if (!store.load())
        return 1;
    ChoresWindow window(&store);
    window.show();
    return QApplication::exec();
}
