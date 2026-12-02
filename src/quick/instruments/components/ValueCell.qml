import QtQuick
import QtQuick.Controls.Fusion

// One value, drawn by the value visualiser for its type (components/values/<Type>.qml in any
// library, design 0034), or as text. info is what sonde.read() or sonde.describeValue() gives:
// {value, text, typeName}.
Item {
    id: cell

    property var info: null
    property var previous
    readonly property url visualiserUrl: info ? sonde.visualiser(info.typeName) : ""

    implicitWidth: visual.status === Loader.Ready ? visual.implicitWidth : label.implicitWidth
    implicitHeight: Math.max(22, visual.status === Loader.Ready ? visual.implicitHeight : 0)

    function load() {
        if (cell.visualiserUrl.toString() === "" || !cell.info) {
            visual.source = ""
            return
        }
        visual.setSource(cell.visualiserUrl, {
            value: cell.info.value,
            typeName: cell.info.typeName,
            previous: cell.previous
        })
    }

    onVisualiserUrlChanged: load()
    onInfoChanged: {
        if (visual.item) {
            visual.item.previous = cell.previous
            visual.item.value = cell.info ? cell.info.value : undefined
        } else {
            load()
        }
    }
    Component.onCompleted: load()

    Loader {
        id: visual
        anchors.fill: parent
    }

    // Text when there is no visualiser, or it didn't load (an untrusted file, say).
    Label {
        id: label
        anchors.fill: parent
        visible: visual.status !== Loader.Ready
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        text: cell.info ? cell.info.text : ""
    }
}
