import QtQuick
import ".."

// A QSizeF: its size, and a box to scale (a value visualiser, design 0034).
RectView {
    required property var value
    required property string typeName
    property var previous

    boxWidth: value ? value.width : 0
    boxHeight: value ? value.height : 0
}
