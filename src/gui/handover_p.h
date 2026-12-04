#pragma once

/// @file handover_p.h
/// @brief Private: the hand-over panel's state, which the Widgets and Quick integrations
///        draw (design 0048).

#include <sonde/sonde_gui_export.h>

#include <QtCore/QJsonObject>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QPointF>
#include <QtCore/QString>

#include <QtGui/QWindow>

namespace Sonde {

class Server;

/// @brief What the hand-over panel shows, and what its button does: one per Server.
///
/// The panel follows these properties; its button calls handTo(). Who has control decides
/// which tools the server holds: while the user has it, the tools that act are refused.
class SONDE_GUI_EXPORT HandoverState : public QObject
{
    Q_OBJECT
    /// @brief Who has control: "agent", "user", or "question" (the user, asked something).
    Q_PROPERTY(QString turn READ turn NOTIFY changed)
    /// @brief The agent's latest message.
    Q_PROPERTY(QString message READ message NOTIFY changed)
    /// @brief When the message was set, as "14:05".
    Q_PROPERTY(QString time READ time NOTIFY changed)
    /// @brief Where the panel sits: "bottomRight", "bottomLeft", "topRight" or "topLeft".
    Q_PROPERTY(QString corner READ corner WRITE setCorner NOTIFY changed)
    /// @brief Whether the panel is folded to its light.
    Q_PROPERTY(bool folded READ folded WRITE setFolded NOTIFY changed)
    /// @brief Whether the user's turn is being recorded for the agent (design 0049).
    Q_PROPERTY(bool recording READ recording NOTIFY changed)

public:
    /// @brief The state for @p server, whose tools it holds and releases.
    explicit HandoverState(Server *server);

    /// @brief See the property.
    QString turn() const { return m_turn; }
    /// @brief See the property.
    QString message() const { return m_message; }
    /// @brief See the property.
    QString time() const { return m_time; }
    /// @brief See the property.
    QString corner() const { return m_corner; }
    /// @brief Moves the panel to @p corner (ignored if it isn't one of the four).
    void setCorner(const QString &corner);
    /// @brief See the property.
    bool folded() const { return m_folded; }
    /// @brief Folds or unfolds the panel.
    void setFolded(bool folded);

    /// @brief See the property.
    bool recording() const { return m_recording; }

    /// @brief Whether the user has control (turn "user" or "question").
    bool userHasControl() const { return m_turn != QLatin1StringView("agent"); }

    /// @brief The agent sets the turn and its message: "agent" (it works) or "user" (it
    ///        hands over; @p question makes it a question).
    void setByAgent(const QString &turn, const QString &message, bool question);
    /// @brief Starts recording the user's turn (design 0049).
    /// @return An empty string, or why it can't.
    QString startRecording();

    /// @brief The panel's button: the user hands control to @p to ("agent" or "user"),
    ///        with @p reply, the text in the panel's box.
    Q_INVOKABLE void handTo(const QString &to, const QString &reply);
    /// @brief The panel's second button on a recorded turn: the user hands control to the
    ///        agent without what they did, which is thrown away (design 0049).
    Q_INVOKABLE void handToWithoutRecording(const QString &reply);

    /// @brief The window the panel is in, or nullptr.
    QWindow *window() const;
    /// @brief The panel, or nullptr.
    QObject *panel() const;
    /// @brief Shows the panel in @p window (moving it there from another window).
    /// @return An empty string, or why it can't be shown.
    QString showIn(QWindow *window);
    /// @brief Removes the panel; the agent has control again.
    void close();

    /// @brief Whether a panel of any server's covers @p pos (window coordinates) in @p window.
    static bool covers(QWindow *window, const QPointF &pos);

Q_SIGNALS:
    /// @brief A property changed.
    void changed();
    /// @brief The user pressed the panel's button: control goes to @p to, with @p reply, and
    ///        @p recording, what they showed (empty unless the turn was recorded and they
    ///        handed it to the agent).
    void handedOver(const QString &to, const QString &reply, const QJsonObject &recording);

private:
    /// @brief Holds the acting tools while the user has control, or releases them.
    void updateHeldTools();

    Server *m_server; ///< The server whose tools are held.
    QString m_turn = QStringLiteral("agent"); ///< See the property.
    QString m_message; ///< See the property.
    QString m_time; ///< See the property.
    QString m_corner = QStringLiteral("bottomRight"); ///< See the property.
    bool m_folded = false; ///< See the property.
    bool m_recording = false; ///< See the property.
    bool m_discarded = false; ///< While handing over without the recording.
    /// @brief Stops recording: @return the recording, or an empty object.
    QJsonObject stopRecording();
    QPointer<QWindow> m_window; ///< The panel's window.
    QPointer<QObject> m_panel; ///< The panel.
};

/// @brief Registers app_handover and adds the `handover` event source (design 0048).
void installHandoverTool(Server &server);

} // namespace Sonde
