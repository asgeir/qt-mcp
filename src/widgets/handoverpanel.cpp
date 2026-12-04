/// @file handoverpanel.cpp
/// @brief The hand-over panel in a Qt Widgets window (design 0048).

#include "handoverpanel_p.h"

#include "handover_p.h"

#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtWidgets/QFrame>
#include <QtWidgets/QGridLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPushButton>

#include <optional>

namespace Sonde {

namespace {

/// @brief Space between the panel and the window's edges.
constexpr int kMargin = 12;
/// @brief The panel's width, unfolded.
constexpr int kWidth = 300;
/// @brief The light's diameter.
constexpr int kLight = 16;

/// @brief The light's colour for @p turn.
QColor lightColor(const QString &turn)
{
    if (turn == QLatin1StringView("agent"))
        return { 0x2e, 0x9d, 0x4f }; // green: the agent works
    if (turn == QLatin1StringView("question"))
        return { 0xe0, 0xa0, 0x20 }; // amber: a question for the user
    return { 0xd0, 0x42, 0x3a }; // red: the user's turn
}

/// @brief The panel's heading for @p turn.
QString heading(const QString &turn)
{
    if (turn == QLatin1StringView("agent"))
        return QStringLiteral("Agent working");
    if (turn == QLatin1StringView("question"))
        return QStringLiteral("Question for you");
    return QStringLiteral("Your turn");
}

/// @brief The light: who has control. A click folds or unfolds the panel.
class Light : public QWidget
{
public:
    /// @brief A light following @p state.
    Light(HandoverState *state, QWidget *parent) : QWidget(parent), m_state(state)
    {
        setFixedSize(kLight, kLight);
        setCursor(Qt::PointingHandCursor);
        setToolTip(QStringLiteral("Fold or unfold"));
    }

protected:
    /// @brief Draws the light.
    void paintEvent(QPaintEvent * /*event*/) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(lightColor(m_state->turn()));
        p.drawEllipse(rect().adjusted(1, 1, -1, -1));
        if (m_state->recording()) { // a white dot: recording (design 0049)
            p.setBrush(Qt::white);
            p.drawEllipse(QRectF(rect()).center(), kLight / 5.0, kLight / 5.0);
        }
    }
    /// @brief Folds or unfolds the panel.
    void mousePressEvent(QMouseEvent *event) override
    {
        event->accept();
        m_state->setFolded(!m_state->folded());
    }

private:
    HandoverState *m_state; ///< What it shows.
};

/// @brief The panel: a frame over a corner of the window's top-level widget.
class Panel : public QFrame
{
public:
    /// @brief A panel over @p top, following @p state.
    Panel(QWidget *top, HandoverState *state)
        : QFrame(top),
          m_state(state),
          m_light(new Light(state, this)),
          m_heading(new QLabel(this)),
          m_time(new QLabel(this)),
          m_message(new QLabel(this)),
          m_recordingNote(new QLabel(this)),
          m_reply(new QLineEdit(this)),
          m_button(new QPushButton(this)),
          m_withoutButton(new QPushButton(this))
    {
        setObjectName(QStringLiteral("sondeHandoverPanel"));
        setProperty("sondeHandoverPanel", true);
        setFrameShape(QFrame::StyledPanel);
        setAutoFillBackground(true);

        QFont bold = m_heading->font();
        bold.setBold(true);
        m_heading->setFont(bold);
        m_message->setObjectName(QStringLiteral("sondeHandoverMessage"));
        m_message->setWordWrap(true);
        m_message->setTextFormat(Qt::PlainText);
        m_recordingNote->setObjectName(QStringLiteral("sondeHandoverRecording"));
        m_recordingNote->setWordWrap(true);
        m_recordingNote->setText(QStringLiteral(
                "Your clicks, keys and typing are recorded for the agent. Passwords aren't."));
        m_reply->setObjectName(QStringLiteral("sondeHandoverReply"));
        m_reply->setPlaceholderText(QStringLiteral("Reply (optional)"));
        m_button->setObjectName(QStringLiteral("sondeHandoverButton"));
        m_withoutButton->setObjectName(QStringLiteral("sondeHandoverWithoutButton"));
        m_withoutButton->setText(QStringLiteral("Hand back without it"));

        auto *grid = new QGridLayout(this);
        grid->setContentsMargins(8, 6, 8, 8);
        grid->addWidget(m_light, 0, 0);
        grid->addWidget(m_heading, 0, 1);
        grid->addWidget(m_time, 0, 2, Qt::AlignRight);
        grid->addWidget(m_message, 1, 0, 1, 3);
        grid->addWidget(m_recordingNote, 2, 0, 1, 3);
        grid->addWidget(m_reply, 3, 0, 1, 3);
        grid->addWidget(m_button, 4, 0, 1, 3);
        grid->addWidget(m_withoutButton, 5, 0, 1, 3);
        grid->setColumnStretch(1, 1);

        QObject::connect(m_button, &QPushButton::clicked, this, [this] {
            const QString reply = m_reply->text();
            m_reply->clear();
            m_state->handTo(m_state->userHasControl() ? QStringLiteral("agent")
                                                      : QStringLiteral("user"),
                            reply);
        });
        QObject::connect(m_withoutButton, &QPushButton::clicked, this, [this] {
            const QString reply = m_reply->text();
            m_reply->clear();
            m_state->handToWithoutRecording(reply);
        });
        QObject::connect(m_reply, &QLineEdit::returnPressed, m_button, &QPushButton::click);
        QObject::connect(state, &HandoverState::changed, this, [this] { refresh(); });
        top->installEventFilter(this);
        refresh();
        show();
    }

    /// @brief Stops following the state: when the window goes, the state hears of it while
    ///        this panel is half destroyed.
    ~Panel() override { QObject::disconnect(m_state, nullptr, this, nullptr); }
    Panel(const Panel &) = delete; ///< Not copyable.
    Panel &operator=(const Panel &) = delete; ///< Not copyable.
    Panel(Panel &&) = delete; ///< Not movable.
    Panel &operator=(Panel &&) = delete; ///< Not movable.

    /// @brief Keeps the panel in its corner, above the window's other widgets.
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == parentWidget()
            && (event->type() == QEvent::Resize || event->type() == QEvent::ChildAdded)) {
            place();
        }
        return QFrame::eventFilter(watched, event);
    }

protected:
    /// @brief Starts a drag to another corner.
    void mousePressEvent(QMouseEvent *event) override
    {
        m_dragFrom = event->position().toPoint();
        event->accept();
    }
    /// @brief Follows the drag.
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (m_dragFrom)
            move(mapToParent(event->position().toPoint()) - *m_dragFrom);
        event->accept();
    }
    /// @brief Ends a drag in the nearest corner.
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (m_dragFrom) {
            m_dragFrom.reset();
            const QPoint centre = geometry().center();
            const QPoint middle = parentWidget()->rect().center();
            m_state->setCorner(QString::fromLatin1(centre.y() < middle.y() ? "top" : "bottom")
                               + QString::fromLatin1(centre.x() < middle.x() ? "Left" : "Right"));
            place();
        }
        event->accept();
    }

private:
    /// @brief Shows the state.
    void refresh()
    {
        const QString turn = m_state->turn();
        const bool folded = m_state->folded();
        m_heading->setText(m_state->recording() ? QStringLiteral("Show me (recording)")
                                                : heading(turn));
        m_recordingNote->setVisible(!folded && m_state->recording());
        m_time->setText(m_state->time());
        m_message->setText(m_state->message());
        m_button->setText(m_state->userHasControl() ? QStringLiteral("Hand to agent")
                                                    : QStringLiteral("Take back"));
        m_heading->setVisible(!folded);
        m_time->setVisible(!folded);
        m_message->setVisible(!folded && !m_state->message().isEmpty());
        m_reply->setVisible(!folded && m_state->userHasControl());
        m_button->setVisible(!folded);
        m_withoutButton->setVisible(!folded && m_state->recording());
        m_light->update();
        if (folded) {
            setFixedSize(kLight + 16, kLight + 14);
        } else {
            setMinimumSize(0, 0);
            setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
            setFixedWidth(kWidth);
            setFixedHeight(layout()->heightForWidth(kWidth) > 0 ? layout()->heightForWidth(kWidth)
                                                                : sizeHint().height());
        }
        place();
    }
    /// @brief Moves the panel to its corner, and above the window's other widgets.
    void place()
    {
        const QRect area = parentWidget()->rect();
        const QString corner = m_state->corner();
        const int x = corner.endsWith(QLatin1StringView("Left")) ? kMargin
                                                                 : area.width() - width() - kMargin;
        const int y = corner.startsWith(QLatin1StringView("top"))
                ? kMargin
                : area.height() - height() - kMargin;
        move(qMax(0, x), qMax(0, y));
        raise();
    }

    HandoverState *m_state; ///< What it shows.
    Light *m_light = nullptr; ///< Who has control.
    QLabel *m_heading = nullptr; ///< "Your turn", ...
    QLabel *m_time = nullptr; ///< When the message was set.
    QLabel *m_message = nullptr; ///< The agent's message.
    QLabel *m_recordingNote = nullptr; ///< That the turn is recorded (design 0049).
    QLineEdit *m_reply = nullptr; ///< The user's reply.
    QPushButton *m_button = nullptr; ///< "Hand to agent" or "Take back".
    QPushButton *m_withoutButton = nullptr; ///< On a recorded turn: without the recording.
    std::optional<QPoint> m_dragFrom; ///< Where a drag started, in the panel.
};

} // namespace

QObject *createHandoverPanelWidget(QWidget *top, QObject *state)
{
    auto *handover = qobject_cast<HandoverState *>(state);
    if (!handover)
        return nullptr;
    return new Panel(top, handover);
}

} // namespace Sonde
