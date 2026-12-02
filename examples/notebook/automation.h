#pragma once

/// @file automation.h
/// @brief The notebook's automation interface, done the way a release build should
///        (notes/guide/release.md): off until the user turns it on, visible while on,
///        asking the user before a client gets in, and confirming what destroys data.

#include <sonde/server.h>

#include <QtCore/QObject>

#include <functional>

class NotesStore;

/// @brief Whatever asks the user: dialogs in the application, a script in its tests.
class Asker
{
public:
    /// @brief Creates it.
    Asker() = default;
    /// @brief Destroys it.
    virtual ~Asker() = default;
    Q_DISABLE_COPY_MOVE(Asker)

    /// @brief A client asks to connect: approve or deny @p request, now or later. If the
    ///        client goes away first, SessionRequest::onCancelled() says so.
    virtual void askToConnect(const Sonde::SessionRequest &request) = 0;

    /// @brief A client asks to delete note @p title, in tool call @p call: call @p answer
    ///        with whether the user agreed, now or later. If the client cancels the call or
    ///        goes away first, ToolCall::onCancelled() says so.
    virtual void askToDelete(const QString &title, const Sonde::ToolCall &call,
                             std::function<void(bool)> answer) = 0;
};

/// @brief The MCP server and its tools, over @p store.
///
/// Only Sonde::Core: none of Sonde's built-in tools (object_set, input_click, ...), which
/// would let a client do anything the application can. The four tools here go through
/// NotesStore, so they get its undo, as an edit by hand does.
class Automation : public QObject
{
    Q_OBJECT
public:
    /// @brief The interface over @p store, asking @p asker; not listening yet.
    Automation(NotesStore *store, Asker *asker, QObject *parent = nullptr);

    /// @brief Starts listening on local socket @p name, which only this user can open.
    /// @return Whether it is listening.
    bool start(const QString &name);
    /// @brief Stops listening, and disconnects every client.
    void stop();
    /// @brief Whether it is listening.
    bool isRunning() const;
    /// @brief The socket's full path or pipe name, for the user's MCP client.
    QString endpoint() const;

    /// @brief The connected clients that were let in.
    QList<Sonde::SessionInfo> clients() const;
    /// @brief Disconnects client @p id.
    void disconnectClient(const QString &id);

Q_SIGNALS:
    /// @brief It started or stopped.
    void runningChanged(bool running);
    /// @brief A client was let in, or left.
    void clientsChanged();

private:
    /// @brief Registers note_list, note_read, note_append and note_delete.
    void addTools();

    NotesStore *m_store; ///< The notes.
    Asker *m_asker; ///< Asks the user.
    Sonde::Server m_server; ///< The MCP server.
};
