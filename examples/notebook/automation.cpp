/// @file automation.cpp
/// @brief The notebook's tools, approval and limits.

#include "automation.h"
#include "notesstore.h"

#include <sonde/schema.h>

#include <QtCore/QJsonArray>

#include <chrono>

using namespace std::chrono_literals;

namespace {

/// @brief Limits for one user and an assistant or two (release.md, Step 5).
Sonde::ServerLimits limits()
{
    Sonde::ServerLimits l;
    l.maxSessions = 2;
    l.maxHttpConnections = 4;
    l.maxRequestBytes = qsizetype{ 64 } * 1024;
    l.maxConcurrentToolCalls = 2;
    l.approvalTimeout = 2min;
    return l;
}

/// @brief The "title" argument of @p args, trimmed.
QString titleOf(const QJsonObject &args)
{
    return args.value(QStringLiteral("title")).toString().trimmed();
}

} // namespace

Automation::Automation(NotesStore *store, Asker *asker, QObject *parent)
    : QObject(parent), m_store(store), m_asker(asker)
{
    m_server.setServerInfo(QStringLiteral("notebook"), QStringLiteral("1.0"));
    m_server.setInstructions(
            QStringLiteral("The user's notebook. List notes with note_list, read one with "
                           "note_read, add to one with note_append. note_delete asks the user "
                           "first. Every change can be undone by the user."));
    m_server.setLimits(limits());
    // Before listening, so that every client is asked (design 0033).
    m_server.setSessionApproval(
            [this](const Sonde::SessionRequest &request) { m_asker->askToConnect(request); });
    connect(&m_server, &Sonde::Server::sessionStarted, this, &Automation::clientsChanged);
    connect(&m_server, &Sonde::Server::sessionEnded, this, &Automation::clientsChanged);
    addTools();
}

bool Automation::start(const QString &name)
{
    if (m_server.isListeningLocal())
        return true;
    if (!m_server.listenLocal(name))
        return false;
    Q_EMIT runningChanged(true);
    return true;
}

void Automation::stop()
{
    if (!m_server.isListeningLocal())
        return;
    m_server.close();
    Q_EMIT runningChanged(false);
    Q_EMIT clientsChanged();
}

bool Automation::isRunning() const
{
    return m_server.isListeningLocal();
}

QString Automation::endpoint() const
{
    return m_server.localServerName();
}

QList<Sonde::SessionInfo> Automation::clients() const
{
    return m_server.sessions();
}

void Automation::disconnectClient(const QString &id)
{
    m_server.endSession(id);
}

void Automation::addTools()
{
    using Sonde::JsonType;
    namespace Schema = Sonde::Schema;
    const QJsonObject readOnly{ { QStringLiteral("readOnlyHint"), true } };

    Sonde::ToolDefinition list;
    list.name = QStringLiteral("note_list");
    list.description = QStringLiteral("The titles of the notes, in order.");
    list.annotations = readOnly;
    m_server.addTool(list, [this](const QJsonObject &) {
        QJsonArray titles;
        for (const Note &n : m_store->notes())
            titles.append(n.title);
        return Sonde::ToolResult::structured({ { QStringLiteral("titles"), titles } });
    });

    Sonde::ToolDefinition read;
    read.name = QStringLiteral("note_read");
    read.description = QStringLiteral("The text of one note.");
    read.inputSchema =
            Schema::object({ { QStringLiteral("title"),
                               Schema::property(JsonType::String, "The note's title.") } },
                           { QStringLiteral("title") });
    read.annotations = readOnly;
    m_server.addTool(read, [this](const QJsonObject &args) {
        const qsizetype at = m_store->indexOf(titleOf(args));
        if (at < 0) {
            return Sonde::ToolResult::error(
                    QStringLiteral("No note is titled '%1'").arg(titleOf(args)));
        }
        return Sonde::ToolResult::text(m_store->notes().at(at).text);
    });

    Sonde::ToolDefinition append;
    append.name = QStringLiteral("note_append");
    append.description = QStringLiteral(
            "Appends text to a note, as a new line, or adds the note if there is none with "
            "that title. The user can undo it.");
    append.inputSchema = Schema::object(
            { { QStringLiteral("title"),
                Schema::property(JsonType::String, "The note's title (1 to 100 characters).") },
              { QStringLiteral("text"),
                Schema::property(JsonType::String,
                                 "What to append (at most 10000 characters).") } },
            { QStringLiteral("title"), QStringLiteral("text") });
    m_server.addTool(append, [this](const QJsonObject &args) {
        // The schema checks the types; the handler checks what else matters (release.md).
        const QString title = titleOf(args);
        const QString text = args.value(QStringLiteral("text")).toString();
        if (title.isEmpty() || title.size() > 100) {
            return Sonde::ToolResult::error(
                    QStringLiteral("The title must be 1 to 100 characters"));
        }
        if (text.size() > 10000) {
            return Sonde::ToolResult::error(
                    QStringLiteral("The text must be at most 10000 characters"));
        }
        m_store->append(title, text);
        return Sonde::ToolResult::text(QStringLiteral("Appended to '%1'").arg(title));
    });

    Sonde::ToolDefinition remove;
    remove.name = QStringLiteral("note_delete");
    remove.description = QStringLiteral(
            "Deletes a note, after the user agrees in a dialog. The user can undo it.");
    remove.inputSchema =
            Schema::object({ { QStringLiteral("title"),
                               Schema::property(JsonType::String, "The note's title.") } },
                           { QStringLiteral("title") });
    remove.annotations = { { QStringLiteral("destructiveHint"), true } };
    // Asynchronous: the call waits for the user's answer without blocking the window.
    m_server.addAsyncTool(remove, [this](const Sonde::ToolCall &call) {
        const QString title = titleOf(call.arguments());
        if (m_store->indexOf(title) < 0) {
            call.fail(QStringLiteral("No note is titled '%1'").arg(title));
            return;
        }
        m_asker->askToDelete(title, call, [this, call, title](bool agreed) {
            if (call.isFinished())
                return; // cancelled meanwhile
            if (!agreed) {
                call.fail(QStringLiteral("The user didn't agree to delete '%1'").arg(title));
                return;
            }
            if (!m_store->remove(title)) {
                call.fail(QStringLiteral("'%1' was deleted meanwhile").arg(title));
                return;
            }
            call.finish(Sonde::ToolResult::text(QStringLiteral("Deleted '%1'").arg(title)));
        });
    });
}
