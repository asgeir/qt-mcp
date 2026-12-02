import QtQuick
import QtQuick.Controls.Fusion

// A bool: a tick or a cross (a value visualiser, design 0034).
Label {
    required property var value
    required property string typeName
    property var previous

    verticalAlignment: Text.AlignVCenter
    text: value ? "✓ true" : "✗ false"
    color: value ? "#2e7d32" : "#9e9e9e"
}
