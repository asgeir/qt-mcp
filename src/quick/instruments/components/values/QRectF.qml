import QtQuick
import ".."

// A QRectF: its position, its size, and a box to scale (a value visualiser, design 0034).
RectView {
    required property var value
    required property string typeName
    property var previous

    hasPosition: true
    boxX: value ? value.x : 0
    boxY: value ? value.y : 0
    boxWidth: value ? value.width : 0
    boxHeight: value ? value.height : 0
}
