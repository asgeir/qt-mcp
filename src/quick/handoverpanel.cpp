/// @file handoverpanel.cpp
/// @brief The hand-over panel in a Qt Quick window (design 0048).

#include "handoverpanel_p.h"

#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>

namespace Sonde {

namespace {

/// @brief The panel, in plain Qt Quick (no Controls, which the application may not have).
constexpr const char *kPanelQml = R"QML(
import QtQuick

Rectangle {
    id: panel
    required property QtObject handover
    readonly property bool sondeHandoverPanel: true
    readonly property bool usersTurn: handover.turn !== "agent"
    readonly property int margin: 12
    objectName: "sondeHandoverPanel"
    z: 1000000
    width: handover.folded ? 30 : 300
    height: handover.folded ? 30 : column.implicitHeight + 16
    x: handover.corner.endsWith("Left") ? margin : (parent ? parent.width - width - margin : 0)
    y: handover.corner.startsWith("top") ? margin : (parent ? parent.height - height - margin : 0)
    color: "#f4f4f4"
    border.color: "#9a9a9a"
    radius: 6

    // A drag on the panel ends in the nearest corner.
    MouseArea {
        anchors.fill: parent
        property point from
        onPressed: (mouse) => { from = Qt.point(mouse.x, mouse.y) }
        onPositionChanged: (mouse) => {
            panel.x += mouse.x - from.x
            panel.y += mouse.y - from.y
        }
        onReleased: {
            const top = panel.y + panel.height / 2 < panel.parent.height / 2
            const left = panel.x + panel.width / 2 < panel.parent.width / 2
            panel.handover.corner = (top ? "top" : "bottom") + (left ? "Left" : "Right")
            // Bind again: the drag replaced the bindings with values.
            panel.x = Qt.binding(() => panel.handover.corner.endsWith("Left") ? panel.margin
                    : panel.parent.width - panel.width - panel.margin)
            panel.y = Qt.binding(() => panel.handover.corner.startsWith("top") ? panel.margin
                    : panel.parent.height - panel.height - panel.margin)
        }
    }

    Column {
        id: column
        x: 8; y: 7
        width: panel.width - 16
        spacing: 6

        Item {
            width: parent.width
            height: 16
            Rectangle {
                id: light
                width: 16; height: 16; radius: 8
                color: panel.handover.turn === "agent" ? "#2e9d4f"
                     : panel.handover.turn === "question" ? "#e0a020" : "#d0423a"
                // A white dot: the turn is recorded (design 0049).
                Rectangle {
                    visible: panel.handover.recording
                    anchors.centerIn: parent
                    width: 6; height: 6; radius: 3
                    color: "white"
                }
                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -4
                    onClicked: panel.handover.folded = !panel.handover.folded
                }
            }
            Text {
                visible: !panel.handover.folded
                x: 24
                anchors.verticalCenter: light.verticalCenter
                font.bold: true
                text: panel.handover.recording ? "Show me (recording)"
                    : panel.handover.turn === "agent" ? "Agent working"
                    : panel.handover.turn === "question" ? "Question for you" : "Your turn"
            }
            Text {
                visible: !panel.handover.folded
                anchors.right: parent.right
                anchors.verticalCenter: light.verticalCenter
                color: "#666666"
                text: panel.handover.time
            }
        }
        Text {
            objectName: "sondeHandoverMessage"
            visible: !panel.handover.folded && text.length > 0
            width: parent.width
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: panel.handover.message
        }
        Text {
            objectName: "sondeHandoverRecording"
            visible: !panel.handover.folded && panel.handover.recording
            width: parent.width
            wrapMode: Text.Wrap
            text: "Your clicks, keys and typing are recorded for the agent. Passwords aren't."
        }
        Rectangle {
            visible: !panel.handover.folded && panel.usersTurn
            width: parent.width
            height: 26
            color: "white"
            border.color: reply.activeFocus ? "#4a7bd0" : "#b0b0b0"
            radius: 3
            TextInput {
                id: reply
                objectName: "sondeHandoverReply"
                anchors.fill: parent
                anchors.margins: 5
                clip: true
                onAccepted: button.press()
                Text {
                    visible: !reply.text.length && !reply.activeFocus
                    color: "#999999"
                    text: "Reply (optional)"
                }
            }
        }
        Rectangle {
            id: button
            objectName: "sondeHandoverButton"
            visible: !panel.handover.folded
            width: parent.width
            height: 28
            radius: 4
            color: buttonArea.pressed ? "#d8d8d8" : "#e8e8e8"
            border.color: "#9a9a9a"
            function press() {
                const text = reply.text
                reply.text = ""
                panel.handover.handTo(panel.usersTurn ? "agent" : "user", text)
            }
            Text {
                anchors.centerIn: parent
                text: panel.usersTurn ? "Hand to agent" : "Take back"
            }
            MouseArea {
                id: buttonArea
                anchors.fill: parent
                onClicked: button.press()
            }
        }
        Rectangle {
            id: withoutButton
            objectName: "sondeHandoverWithoutButton"
            visible: !panel.handover.folded && panel.handover.recording
            width: parent.width
            height: 28
            radius: 4
            color: withoutArea.pressed ? "#d8d8d8" : "#e8e8e8"
            border.color: "#9a9a9a"
            Text {
                anchors.centerIn: parent
                text: "Hand back without it"
            }
            MouseArea {
                id: withoutArea
                anchors.fill: parent
                onClicked: {
                    const text = reply.text
                    reply.text = ""
                    panel.handover.handToWithoutRecording(text)
                }
            }
        }
    }
}
)QML";

} // namespace

Expected<QObject *> createHandoverPanelItem(QQuickWindow *window, QObject *state)
{
    QQmlEngine *engine = qmlEngine(window->contentItem());
    if (!engine)
        engine = qmlEngine(window);
    if (!engine) {
        // A window built in C++ alone: the panel brings an engine of its own.
        engine = window->findChild<QQmlEngine *>(QStringLiteral("sondeHandoverEngine"));
        if (!engine) {
            engine = new QQmlEngine(window);
            engine->setObjectName(QStringLiteral("sondeHandoverEngine"));
        }
    }
    QQmlComponent component(engine);
    // A local URL: the engine loads anything else asynchronously.
    component.setData(kPanelQml, QUrl(QStringLiteral("qrc:/sonde/handover-panel.qml")));
    QObject *created = component.createWithInitialProperties(
            { { QStringLiteral("handover"), QVariant::fromValue(state) } });
    auto *item = qobject_cast<QQuickItem *>(created);
    if (!item) {
        delete created;
        return failure(QStringLiteral("The hand-over panel couldn't be made: %1")
                               .arg(component.errorString().trimmed()));
    }
    item->setParent(window->contentItem());
    item->setParentItem(window->contentItem());
    return item;
}

} // namespace Sonde
