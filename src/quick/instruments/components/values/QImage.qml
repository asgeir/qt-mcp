import QtQuick
import QtQuick.Controls.Fusion

// An image: a small copy and its size (a value visualiser, design 0034).
Row {
    id: view

    required property var value
    required property string typeName
    property var previous
    readonly property var info: sonde.describeValue(value)

    spacing: 6
    Image {
        anchors.verticalCenter: parent.verticalCenter
        source: view.info.imageUrl || ""
        sourceSize.height: 48
        fillMode: Image.PreserveAspectFit
        height: Math.min(48, implicitHeight)
    }
    Label {
        anchors.verticalCenter: parent.verticalCenter
        text: view.info.text
        elide: Text.ElideRight
    }
}
