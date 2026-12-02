import QtQuick
import QtQuick.Controls.Fusion

// A colour: a swatch and its name (a value visualiser, design 0034).
Row {
    required property var value
    required property string typeName
    property var previous

    spacing: 6
    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: 18
        height: 14
        radius: 2
        color: parent.value
        border.color: "#808080"
    }
    Label {
        anchors.verticalCenter: parent.verticalCenter
        text: String(parent.value)
    }
}
