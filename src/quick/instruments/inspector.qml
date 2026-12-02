// sonde-template
// description: Every property of an object, grouped by the class that declares it, or the properties named; a change flashes its row, with a count and when it last changed.
// object: target? = QMainWindow
// param: properties = []  the properties to show, "name" (of target) or "object.name" (of an object you pass); all of target's if empty
// param: intervalMs = 100  how often to read them
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import "components"

ApplicationWindow {
    id: root

    // Each row's last reading ({value, text, typeName}) and the one before, by row.
    property var infos: []
    property var previous: []
    // Changes seen, by row label, for an agent (object_inspect on the window) and the tests.
    property var changeCounts: ({})
    property int readings: 0
    property string problem: ""

    // The rows: one per property, with the object it belongs to.
    function buildRows() {
        rows.clear()
        const wanted = sonde.params.properties
        if (wanted.length === 0) {
            const target = sonde.objects.target
            if (!target) {
                problem = "No target: pass objects.target, the object to inspect"
                return
            }
            const description = sonde.describe(target)
            for (const c of description.classes) {
                for (const p of c.properties) {
                    rows.append({ section: c.name, label: p.name, object: "target",
                                  property: p.name, revision: 0, changes: 0, lastChange: "",
                                  flashAt: 0 })
                }
            }
            return
        }
        for (const name of wanted) {
            const dot = String(name).indexOf(".")
            const object = dot < 0 ? "target" : name.slice(0, dot)
            const property = dot < 0 ? name : name.slice(dot + 1)
            rows.append({ section: object, label: property, object: object,
                          property: property, revision: 0, changes: 0, lastChange: "",
                          flashAt: 0 })
        }
    }

    // Reads every row's property, one call per object, and marks what changed.
    function poll() {
        const byObject = {}
        for (let i = 0; i < rows.count; ++i) {
            const r = rows.get(i)
            if (!byObject[r.object])
                byObject[r.object] = []
            byObject[r.object].push(r.property)
        }
        const read = {}
        for (const object in byObject) {
            const o = sonde.objects[object]
            read[object] = o ? sonde.read(o, byObject[object]) : {}
        }
        const now = Date.now()
        const counts = root.changeCounts
        for (let i = 0; i < rows.count; ++i) {
            // rows.get() is live: read what is needed before setProperty() changes it.
            const r = rows.get(i)
            const key = r.section + "." + r.label
            const changes = r.changes + 1
            const revision = r.revision + 1
            const info = read[r.object][r.property]
            const old = root.infos[i]
            const changed = readings > 0 && (old ? old.text : undefined) !== (info ? info.text : undefined)
            root.previous[i] = changed ? (old ? old.value : undefined) : root.previous[i]
            root.infos[i] = info || { value: undefined, text: "(none)", typeName: "" }
            if (changed) {
                rows.setProperty(i, "changes", changes)
                rows.setProperty(i, "lastChange",
                                 new Date(now).toLocaleTimeString(Qt.locale(), "HH:mm:ss.zzz"))
                rows.setProperty(i, "flashAt", now)
                counts[key] = changes
            }
            if (changed || readings === 0)
                rows.setProperty(i, "revision", revision)
        }
        root.changeCounts = counts
        readings++
    }

    width: 520
    height: 560
    title: "Inspector: " + (sonde.objects.target ? sonde.objects.target.objectName
                                                     || sonde.describe(sonde.objects.target).className
                                                 : "nothing")

    Component.onCompleted: {
        buildRows()
        poll()
    }

    Timer {
        interval: Math.max(10, sonde.params.intervalMs)
        running: true
        repeat: true
        onTriggered: root.poll()
    }

    ListModel {
        id: rows
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 6
        spacing: 4

        Label {
            Layout.fillWidth: true
            visible: root.problem !== ""
            text: root.problem
            color: "#e57373"
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: rows
            section.property: "section"
            section.delegate: Label {
                required property string section
                width: ListView.view.width
                padding: 4
                font.bold: true
                text: section
                background: Rectangle { color: "#e0e0e0" }
            }
            delegate: Rectangle {
                id: row

                required property int index
                required property string label
                required property int revision
                required property int changes
                required property string lastChange
                required property real flashAt

                width: ListView.view.width
                height: Math.max(24, cell.implicitHeight + 4)
                color: "transparent"

                // Flashes when the value changes, and fades over a second.
                Rectangle {
                    id: flash
                    anchors.fill: parent
                    color: "#ffe082"
                    opacity: 0
                }
                onFlashAtChanged: {
                    if (flashAt > 0) {
                        fade.stop()
                        flash.opacity = 0.9
                        fade.start()
                    }
                }
                NumberAnimation {
                    id: fade
                    target: flash
                    property: "opacity"
                    to: 0
                    duration: 1000
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 6
                    anchors.rightMargin: 6
                    spacing: 8
                    Label {
                        Layout.preferredWidth: 150
                        text: row.label
                        elide: Text.ElideRight
                    }
                    ValueCell {
                        id: cell
                        Layout.fillWidth: true
                        // revision: re-read when the value changes.
                        info: row.revision >= 0 ? root.infos[row.index] : null
                        previous: row.revision >= 0 ? root.previous[row.index] : undefined
                    }
                    Label {
                        Layout.preferredWidth: 110
                        horizontalAlignment: Text.AlignRight
                        color: "#757575"
                        text: row.changes > 0 ? row.changes + "×, " + row.lastChange : ""
                    }
                }
            }
        }
    }
}
