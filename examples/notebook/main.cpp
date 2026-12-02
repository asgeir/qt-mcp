/// @file main.cpp
/// @brief Notebook: a small note-taking application whose automation interface is done the
///        way a release build should (notes/guide/release.md, design 0033).
///
/// - Off by default. Settings > "Let AI assistants use this notebook" turns it on, and the
///   choice is remembered; nothing in the environment turns it on.
/// - Visible while on: the status bar says so, and how many assistants are connected.
///   "Connected assistants..." lists them, with a Disconnect button.
/// - Asks first: a dialog shows what an assistant says it is, and which program it runs
///   in, before it can read anything.
/// - Confirms what destroys data: note_delete waits for the user to agree, and every change
///   an assistant makes can be undone (Edit > Undo).

#include "automation.h"
#include "notesstore.h"

#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QPointer>
#include <QtCore/QSettings>
#include <QtGui/QAction>
#include <QtWidgets/QApplication>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListWidget>
#include <QtWidgets/QMainWindow>
#include <QtWidgets/QMenuBar>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSplitter>
#include <QtWidgets/QStatusBar>
#include <QtWidgets/QVBoxLayout>

namespace {

/// @brief "name version" of a client, as it says, or "An unnamed client".
QString clientLabel(const QString &name, const QString &version)
{
    if (name.isEmpty())
        return QObject::tr("An unnamed client");
    return version.isEmpty() ? name : QStringLiteral("%1 %2").arg(name, version);
}

/// @brief What the operating system says about a client, for a person to read.
QString peerLabel(const Sonde::SessionPeer &peer)
{
    if (peer.pid < 0)
        return QObject::tr("The system doesn't say which program it is.");
    QString text = QObject::tr("It runs in %1 (process %2)")
                           .arg(QFileInfo(peer.executable).fileName(), QString::number(peer.pid));
    if (peer.parentPid > 0) {
        text += QObject::tr(", started by %1 (process %2)")
                        .arg(QFileInfo(peer.parentExecutable).fileName(),
                             QString::number(peer.parentPid));
    }
    return text + QLatin1Char('.');
}

/// @brief Asks the user with dialogs.
class DialogAsker : public Asker
{
public:
    /// @brief Shows the dialogs over @p window.
    void setWindow(QWidget *window) { m_window = window; }

    void askToConnect(const Sonde::SessionRequest &request) override
    {
        auto *box = new QMessageBox(
                QMessageBox::Question, QObject::tr("Let an assistant in?"),
                QObject::tr("%1 wants to use your notebook: to read your "
                            "notes, and to add to them.")
                        .arg(clientLabel(request.clientName(), request.clientVersion())),
                QMessageBox::NoButton, m_window);
        box->setInformativeText(peerLabel(request.peer())
                                + QObject::tr("\n\nIt says what it is itself, so let it in only "
                                              "if you just started it."));
        const QPushButton *allow =
                box->addButton(QObject::tr("Let It In"), QMessageBox::AcceptRole);
        box->addButton(QObject::tr("Refuse"), QMessageBox::RejectRole);
        box->setAttribute(Qt::WA_DeleteOnClose);
        // Not exec(): the window stays responsive, and other assistants can ask meanwhile.
        QObject::connect(box, &QMessageBox::finished, box, [box, allow, request] {
            if (box->clickedButton() == allow) {
                request.approve();
            } else {
                request.deny(QObject::tr("The user refused this assistant"));
            }
        });
        // The assistant went away, or the time ran out: nothing left to ask about.
        request.onCancelled([box = QPointer<QMessageBox>(box)] {
            if (box)
                box->close();
        });
        box->open();
    }

    void askToDelete(const QString &title, const Sonde::ToolCall &call,
                     std::function<void(bool)> answer) override
    {
        auto *box = new QMessageBox(QMessageBox::Warning, QObject::tr("Delete a note?"),
                                    QObject::tr("An assistant wants to delete \"%1\".").arg(title),
                                    QMessageBox::NoButton, m_window);
        box->setInformativeText(QObject::tr("You can undo it with Edit > Undo."));
        const QPushButton *remove =
                box->addButton(QObject::tr("Delete"), QMessageBox::DestructiveRole);
        box->addButton(QMessageBox::Cancel);
        box->setAttribute(Qt::WA_DeleteOnClose);
        QObject::connect(box, &QMessageBox::finished, box,
                         [box, remove, answer] { answer(box->clickedButton() == remove); });
        // The assistant cancelled, or went away: nothing left to ask about.
        call.onCancelled([box = QPointer<QMessageBox>(box)] {
            if (box)
                box->close();
        });
        box->open();
    }

private:
    QWidget *m_window = nullptr; ///< The dialogs' parent.
};

/// @brief The connected assistants, with a Disconnect button.
class ClientsDialog : public QDialog
{
public:
    /// @brief Lists @p automation's clients, and follows it.
    ClientsDialog(Automation *automation, QWidget *parent)
        : QDialog(parent), m_automation(automation)
    {
        setWindowTitle(tr("Connected Assistants"));
        auto *layout = new QVBoxLayout(this);
        layout->addWidget(m_list);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
        const QPushButton *disconnect =
                buttons->addButton(tr("Disconnect"), QDialogButtonBox::ActionRole);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(disconnect, &QPushButton::clicked, this, [this] {
            if (const QListWidgetItem *item = m_list->currentItem())
                m_automation->disconnectClient(item->data(Qt::UserRole).toString());
        });
        connect(automation, &Automation::clientsChanged, this, &ClientsDialog::refresh);
        refresh();
    }

private:
    /// @brief Lists the clients again.
    void refresh()
    {
        m_list->clear();
        for (const Sonde::SessionInfo &client : m_automation->clients()) {
            auto *item = new QListWidgetItem(
                    tr("%1, since %2. %3")
                            .arg(clientLabel(
                                         client.clientInfo.value(QStringLiteral("name")).toString(),
                                         client.clientInfo.value(QStringLiteral("version"))
                                                 .toString()),
                                 client.started.toString(QStringLiteral("HH:mm")),
                                 peerLabel(client.peer)),
                    m_list);
            item->setData(Qt::UserRole, client.id);
        }
    }

    Automation *m_automation; ///< Whose clients.
    QListWidget *m_list = new QListWidget(this); ///< One line per client.
};

/// @brief The notebook's window.
class MainWindow : public QMainWindow
{
public:
    /// @brief The window over @p store and @p automation.
    MainWindow(NotesStore *store, Automation *automation) : m_store(store), m_automation(automation)
    {
        setWindowTitle(tr("Notebook"));
        auto *splitter = new QSplitter(this);
        splitter->addWidget(m_titles);
        auto *right = new QWidget(splitter);
        auto *rightLayout = new QVBoxLayout(right);
        auto *add = new QHBoxLayout;
        add->addWidget(m_newTitle);
        auto *addButton = new QPushButton(tr("Add"), right);
        add->addWidget(addButton);
        rightLayout->addLayout(add);
        rightLayout->addWidget(m_text);
        m_text->setReadOnly(true);
        m_newTitle->setPlaceholderText(tr("New note's title"));
        setCentralWidget(splitter);

        QMenu *edit = menuBar()->addMenu(tr("&Edit"));
        edit->addAction(store->undoStack()->createUndoAction(this));
        edit->addAction(store->undoStack()->createRedoAction(this));

        QMenu *settings = menuBar()->addMenu(tr("&Settings"));
        m_enable = settings->addAction(tr("Let AI Assistants Use This Notebook"));
        m_enable->setCheckable(true);
        const QAction *clients = settings->addAction(tr("Connected Assistants..."));
        statusBar()->addPermanentWidget(m_status);

        connect(addButton, &QPushButton::clicked, this, [this] {
            if (!m_newTitle->text().trimmed().isEmpty())
                m_store->append(m_newTitle->text().trimmed(), QString());
            m_newTitle->clear();
        });
        connect(m_titles, &QListWidget::currentRowChanged, this, &MainWindow::showNote);
        connect(store, &NotesStore::changed, this, &MainWindow::refresh);
        connect(m_enable, &QAction::toggled, this, &MainWindow::setAutomation);
        connect(clients, &QAction::triggered, this, [this] {
            auto *dialog = new ClientsDialog(m_automation, this);
            dialog->setAttribute(Qt::WA_DeleteOnClose); // one per opening, gone on close
            dialog->open();
        });
        connect(automation, &Automation::runningChanged, this, &MainWindow::showStatus);
        connect(automation, &Automation::clientsChanged, this, &MainWindow::showStatus);

        // Off unless the user turned it on before: a setting they chose, nothing else.
        m_enable->setChecked(QSettings().value(QStringLiteral("automation"), false).toBool());
        refresh();
        showStatus();
    }

private:
    /// @brief Turns the interface on or off, and remembers the choice.
    void setAutomation(bool on)
    {
        QSettings().setValue(QStringLiteral("automation"), on);
        if (!on) {
            m_automation->stop();
            return;
        }
        // One name per user: the socket is only theirs to open.
        const QString name = QStringLiteral("notebook-%1").arg(QDir::home().dirName());
        if (!m_automation->start(name)) {
            QMessageBox::warning(this, tr("Notebook"),
                                 tr("The automation interface couldn't start: is another "
                                    "Notebook running?"));
            m_enable->setChecked(false);
        }
    }

    /// @brief Says in the status bar whether it is on, and who is connected.
    void showStatus()
    {
        if (!m_automation->isRunning()) {
            m_status->setText(tr("AI assistants: off"));
            return;
        }
        const qsizetype count = m_automation->clients().size();
        m_status->setText(count == 0 ? tr("AI assistants: on, none connected")
                                     : tr("AI assistants: on, %n connected", nullptr,
                                          static_cast<int>(count)));
        m_status->setToolTip(tr("Assistants connect to %1").arg(m_automation->endpoint()));
    }

    /// @brief Lists the notes again.
    void refresh()
    {
        const int row = m_titles->currentRow();
        m_titles->clear();
        for (const Note &n : m_store->notes())
            m_titles->addItem(n.title);
        m_titles->setCurrentRow(qMin(row, m_titles->count() - 1));
        showNote(m_titles->currentRow());
    }

    /// @brief Shows note @p row.
    void showNote(int row)
    {
        m_text->setPlainText(row >= 0 && row < m_store->notes().size()
                                     ? m_store->notes().at(row).text
                                     : QString());
    }

    NotesStore *m_store; ///< The notes.
    Automation *m_automation; ///< The automation interface.
    QListWidget *m_titles = new QListWidget(this); ///< The notes' titles.
    QPlainTextEdit *m_text = new QPlainTextEdit(this); ///< The current note.
    QLineEdit *m_newTitle = new QLineEdit(this); ///< A new note's title.
    QLabel *m_status = new QLabel(this); ///< Whether automation is on.
    QAction *m_enable = nullptr; ///< The setting.
};

} // namespace

/// @brief Starts Notebook, with its automation interface off unless the user turned it on.
int main(int argc, char **argv)
{
    const QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("Sonde Examples"));
    QApplication::setApplicationName(QStringLiteral("Notebook"));

    NotesStore store;
    store.append(QStringLiteral("Welcome"),
                 QStringLiteral("Turn on Settings > Let AI Assistants Use This Notebook, then "
                                "connect an assistant to the socket the status bar names."));
    store.undoStack()->clear();

    DialogAsker asker;
    Automation automation(&store, &asker); // outlives the window and the event loop
    MainWindow w(&store, &automation);
    asker.setWindow(&w);
    w.resize(720, 480);
    w.show();
    return QApplication::exec();
}
