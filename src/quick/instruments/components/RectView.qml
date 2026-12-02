import QtQuick
import QtQuick.Controls.Fusion

// A rectangle or a size, as text and as a box drawn to scale (for the value visualisers of
// QRect, QRectF, QSize and QSizeF).
Row {
    id: view

    property real boxX: 0
    property real boxY: 0
    property real boxWidth: 0
    property real boxHeight: 0
    property bool hasPosition: false

    spacing: 6
    Item {
        anchors.verticalCenter: parent.verticalCenter
        width: 22
        height: 16
        Rectangle {
            readonly property real scale: Math.min(parent.width / Math.max(1, view.boxWidth),
                                                   parent.height / Math.max(1, view.boxHeight))
            anchors.centerIn: parent
            width: Math.max(2, view.boxWidth * scale)
            height: Math.max(2, view.boxHeight * scale)
            color: "transparent"
            border.color: "#4fc3f7"
        }
    }
    Label {
        anchors.verticalCenter: parent.verticalCenter
        text: (view.hasPosition ? view.boxX + ", " + view.boxY + "  " : "")
              + view.boxWidth + " × " + view.boxHeight
    }
}
