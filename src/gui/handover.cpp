/// @file handover.cpp
/// @brief The hand-over panel's state, the app_handover tool and the `handover` event
///        source (design 0048).

#include "handover_p.h"

#include "server_p.h"

#include <sonde/eventsource.h>
#include <sonde/guiintegration.h>
#include <sonde/schema.h>
#include <sonde/server.h>

#include <QtCore/QDateTime>
#include <QtCore/QJsonObject>
#include <QtCore/QSet>

#include <algorithm>
#include <array>

namespace Sonde {

namespace {

/// @brief The tools refused while the user has control: those that act on the application.
const QSet<QString> &actingTools()
{
    static const QSet<QString> tools{
        QStringLiteral("input_click"),   QStringLiteral("input_move"), QStringLiteral("input_drag"),
        QStringLiteral("input_scroll"),  QStringLiteral("input_keys"), QStringLiteral("input_text"),
        QStringLiteral("object_invoke"), QStringLiteral("object_set"), QStringLiteral("qml_eval"),
        QStringLiteral("window_resize"),
    };
    return tools;
}

/// @brief The four corners, as `corner` takes them.
const std::array<QLatin1StringView, 4> kCorners{
    QLatin1StringView("bottomRight"),
    QLatin1StringView("bottomLeft"),
    QLatin1StringView("topRight"),
    QLatin1StringView("topLeft"),
};

/// @brief Every server's state, for covers().
QList<QPointer<HandoverState>> &states()
{
    static QList<QPointer<HandoverState>> list;
    return list;
}

/// @brief The `handover` event source of @p server, or nullptr.
EventSource *handoverSource(const Server &server)
{
    const auto sources = server.eventSources();
    const auto it = std::find_if(sources.cbegin(), sources.cend(), [](const EventSource *s) {
        return s->name() == QLatin1StringView("handover");
    });
    return it == sources.cend() ? nullptr : *it;
}

} // namespace

HandoverState::HandoverState(Server *server) : QObject(server), m_server(server)
{
    states().append(this);
}

void HandoverState::setCorner(const QString &corner)
{
    if (corner == m_corner
        || std::none_of(kCorners.cbegin(), kCorners.cend(),
                        [&corner](QLatin1StringView c) { return corner == c; })) {
        return;
    }
    m_corner = corner;
    Q_EMIT changed();
}

void HandoverState::setFolded(bool folded)
{
    if (folded == m_folded)
        return;
    m_folded = folded;
    Q_EMIT changed();
}

void HandoverState::setByAgent(const QString &turn, const QString &message, bool question)
{
    m_turn = turn == QLatin1StringView("user") && question ? QStringLiteral("question") : turn;
    m_message = message;
    m_time = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm"));
    m_folded = false;
    updateHeldTools();
    Q_EMIT changed();
}

void HandoverState::handTo(const QString &to, const QString &reply)
{
    const bool toAgent = to == QLatin1StringView("agent");
    if (toAgent == !userHasControl())
        return; // a second press, or a button that was already out of date
    m_turn = toAgent ? QStringLiteral("agent") : QStringLiteral("user");
    if (toAgent) {
        m_message = QStringLiteral("Your turn ended; the agent is working.");
        // The press activated the window, as a person's click does; make sure, so focus
        // behaves as in real use while the agent works.
        if (m_window)
            m_window->requestActivate();
    } else {
        m_message = QStringLiteral("You took control back.");
    }
    m_time = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm"));
    updateHeldTools();
    Q_EMIT changed();
    Q_EMIT handedOver(m_turn, reply);
}

QWindow *HandoverState::window() const
{
    return m_panel ? m_window.data() : nullptr;
}

QObject *HandoverState::panel() const
{
    return m_panel;
}

QString HandoverState::showIn(QWindow *window)
{
    if (m_panel && m_window == window)
        return { };
    const auto panel = Gui::createHandoverPanel(window, this);
    if (!panel)
        return panel.error().message;
    if (m_panel) {
        disconnect(m_panel, nullptr, this, nullptr);
        delete m_panel;
    }
    m_panel = *panel;
    m_window = window;
    // A panel that goes with its window gives control back to the agent. No changed():
    // the panel is half destroyed when this runs, and nothing else shows the state.
    connect(m_panel, &QObject::destroyed, this, [this] {
        m_turn = QStringLiteral("agent");
        updateHeldTools();
    });
    return { };
}

void HandoverState::close()
{
    if (m_panel) {
        disconnect(m_panel, nullptr, this, nullptr);
        delete m_panel;
    }
    m_turn = QStringLiteral("agent");
    m_message.clear();
    updateHeldTools();
    Q_EMIT changed();
}

bool HandoverState::covers(QWindow *window, const QPointF &pos)
{
    return std::any_of(states().cbegin(), states().cend(), [window, pos](const auto &state) {
        if (!state || !state->m_panel || state->m_window != window)
            return false;
        const auto where = Gui::objectGeometry(state->m_panel);
        return where && where->window == window && where->rect.contains(pos);
    });
}

void HandoverState::updateHeldTools()
{
    ServerPrivate::get(m_server)->holdTools(
            userHasControl() && m_panel ? actingTools() : QSet<QString>(),
            QStringLiteral("The user has control (the hand-over panel), so tools that act on "
                           "the application are refused. Wait for your turn: event_wait "
                           "{\"sources\": [\"handover\"]}."));
}

namespace {

/// @brief The state of @p server, created on first use.
HandoverState *stateOf(Server *server)
{
    auto *state = server->findChild<HandoverState *>(Qt::FindDirectChildrenOnly);
    if (state)
        return state;
    state = new HandoverState(server);
    QObject::connect(state, &HandoverState::handedOver, server,
                     [server](const QString &to, const QString &reply) {
                         EventSource *source = handoverSource(*server);
                         if (!source)
                             return;
                         const bool toAgent = to == QLatin1StringView("agent");
                         QString message = toAgent
                                 ? QStringLiteral("The user handed control to the agent")
                                 : QStringLiteral("The user took control back");
                         if (!reply.isEmpty())
                             message += QStringLiteral(": \"%1\"").arg(reply);
                         source->emitEvent(LogLevel::Notice, message, { },
                                           QJsonObject{ { QStringLiteral("to"), to },
                                                        { QStringLiteral("reply"), reply } });
                     });
    return state;
}

/// @brief The app_handover tool.
ToolResult handover(Server *server, const QJsonObject &args)
{
    HandoverState *state = stateOf(server);
    const QString to = args.value(QStringLiteral("to")).toString();
    if (to == QLatin1StringView("close")) {
        if (state->userHasControl() && state->panel()) {
            return ToolResult::error(QStringLiteral(
                    "The user has control; wait for your turn before closing the panel."));
        }
        state->close();
        return ToolResult::text(QStringLiteral("The hand-over panel is closed."));
    }
    if (to == QLatin1StringView("agent") && state->userHasControl() && state->panel()) {
        return ToolResult::error(QStringLiteral(
                "The user has control; only they can hand it back, with the panel's button. "
                "Wait: event_wait {\"sources\": [\"handover\"]}."));
    }
    QWindow *window = state->window();
    if (!window || args.contains(QStringLiteral("window"))) {
        const auto found = Gui::findWindow(args.value(QStringLiteral("window")).toString());
        if (!found)
            return ToolResult::error(found.error().message);
        window = *found;
    }
    if (const QString why = state->showIn(window); !why.isEmpty())
        return ToolResult::error(why);
    const bool question = to == QLatin1StringView("question");
    state->setByAgent(question ? QStringLiteral("user") : to,
                      args.value(QStringLiteral("message")).toString(), question);
    if (to != QLatin1StringView("agent")) {
        return ToolResult::text(
                QStringLiteral("The user has control; the panel in %1 shows your message. Tools "
                               "that act are refused until they hand it back. Wait: event_wait "
                               "{\"sources\": [\"handover\"], \"timeoutMs\": 600000}; the "
                               "event has their reply.")
                        .arg(Gui::describeWindow(window)));
    }
    return ToolResult::text(
            QStringLiteral("You have control; the panel in %1 tells the user you are working. "
                           "The user can take control back with its button.")
                    .arg(Gui::describeWindow(window)));
}

} // namespace

void installHandoverTool(Server &server)
{
    if (!handoverSource(server)) {
        server.addEventSource(new EventSource(
                QStringLiteral("handover"),
                QStringLiteral("the user passing control (app_handover)"), &server));
    }
    ToolDefinition def;
    def.name = QStringLiteral("app_handover");
    def.title = QStringLiteral("Take turns");
    def.description = QStringLiteral(
            "Hand the user control with a message in a panel, or show what you are doing. "
            "Wait on 'handover' events.");
    def.inputSchema = Schema::object(
            {
                    { QStringLiteral("to"),
                      Schema::enumProperty({ QStringLiteral("user"), QStringLiteral("question"),
                                             QStringLiteral("agent"), QStringLiteral("close") },
                                           QStringLiteral("Who has control.")) },
                    { QStringLiteral("message"),
                      Schema::property(JsonType::String, QStringLiteral("Shown.")) },
                    { QStringLiteral("window"),
                      Schema::property(JsonType::String, QStringLiteral("Window.")) },
            },
            { QStringLiteral("to") });
    Server *s = &server;
    server.addTool(def, [s](const QJsonObject &args) { return handover(s, args); });
}

} // namespace Sonde
