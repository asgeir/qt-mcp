// sonde-template
// description: Values over time, as lines on a scrolling chart, with the current values above it.
// param: series = ["target.value"]  object.path for each line: an object you pass in objects, then a property path, such as target.geometry.width
// param: seconds = 10  how much history to show
// param: intervalMs = 100  how often to read the values
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts

ApplicationWindow {
    id: root

    readonly property var series: sonde.params.series
    readonly property real seconds: Math.max(1, sonde.params.seconds)
    readonly property var colours: ["#4fc3f7", "#ffb74d", "#81c784", "#e57373", "#ba68c8", "#fff176"]

    // What it has read, for an agent (object_inspect on the window) and the tests.
    property int readings: 0
    property var latest: []
    property var problems: []
    property var points: [] // [{t, values: [...]}], oldest first

    // The value at path, "object.property.property": {value} or {error}.
    function read(path) {
        const parts = String(path).split(".")
        if (parts.length < 2)
            return { error: path + " needs an object and a property, such as target.value" }
        if (!(parts[0] in sonde.objects))
            return { error: "no object '" + parts[0] + "': pass it in objects" }
        let v = sonde.objects[parts[0]]
        for (let i = 1; i < parts.length; ++i) {
            if (v === null || v === undefined)
                return { error: path + ": " + parts.slice(0, i).join(".") + " is null" }
            v = v[parts[i]]
        }
        const n = Number(v)
        return isNaN(n) || typeof v === "object" ? { error: path + " is not a number: " + v }
                                                 : { value: n }
    }

    width: 560
    height: 300
    title: "Strip chart: " + series.join(", ")

    Timer {
        interval: Math.max(10, sonde.params.intervalMs)
        running: true
        repeat: true
        triggeredOnStart: true
        onTriggered: {
            const now = Date.now()
            const values = []
            const issues = []
            for (const path of root.series) {
                const r = root.read(path)
                values.push(r.error ? NaN : r.value)
                if (r.error)
                    issues.push(r.error)
            }
            const points = root.points
            points.push({ t: now, values: values })
            while (points.length > 0 && points[0].t < now - root.seconds * 1000)
                points.shift()
            root.latest = values
            root.problems = issues
            root.readings++
            chart.requestPaint()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 6

        Flow {
            Layout.fillWidth: true
            spacing: 14
            Repeater {
                model: root.series
                delegate: Row {
                    required property string modelData
                    required property int index
                    spacing: 4
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 10
                        height: 10
                        radius: 2
                        color: root.colours[parent.index % root.colours.length]
                    }
                    Label {
                        text: parent.modelData + " = "
                              + (isNaN(root.latest[parent.index]) ? "?" : root.latest[parent.index])
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: root.problems.length > 0
            text: root.problems.join("; ")
            color: "#e57373"
            wrapMode: Text.Wrap
        }

        Canvas {
            id: chart
            Layout.fillWidth: true
            Layout.fillHeight: true

            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                ctx.fillStyle = "#1e1e1e"
                ctx.fillRect(0, 0, width, height)
                const points = root.points
                if (points.length === 0)
                    return
                let lo = Infinity
                let hi = -Infinity
                for (const p of points) {
                    for (const v of p.values) {
                        if (!isNaN(v)) {
                            lo = Math.min(lo, v)
                            hi = Math.max(hi, v)
                        }
                    }
                }
                if (lo === Infinity)
                    return
                if (hi === lo) {
                    hi += 1
                    lo -= 1
                }
                const left = 48
                const top = 6
                const bottom = height - 18
                const span = root.seconds * 1000
                const now = points[points.length - 1].t
                const x = t => left + (width - left - 4) * (1 - (now - t) / span)
                const y = v => bottom - (v - lo) / (hi - lo) * (bottom - top)

                ctx.strokeStyle = "#3a3a3a"
                ctx.fillStyle = "#9e9e9e"
                ctx.font = "11px sans-serif"
                ctx.lineWidth = 1
                for (let k = 0; k <= 4; ++k) {
                    const v = lo + (hi - lo) * k / 4
                    ctx.beginPath()
                    ctx.moveTo(left, y(v))
                    ctx.lineTo(width - 4, y(v))
                    ctx.stroke()
                    ctx.fillText(Number(v.toPrecision(4)).toString(), 2, y(v) + 4)
                }
                ctx.fillText("-" + root.seconds + " s", left, height - 4)
                ctx.fillText("now", width - 26, height - 4)

                ctx.lineWidth = 2
                for (let i = 0; i < root.series.length; ++i) {
                    ctx.strokeStyle = root.colours[i % root.colours.length]
                    ctx.beginPath()
                    let drawing = false
                    for (const p of points) {
                        const v = p.values[i]
                        if (isNaN(v)) {
                            drawing = false
                        } else if (drawing) {
                            ctx.lineTo(x(p.t), y(v))
                        } else {
                            ctx.moveTo(x(p.t), y(v))
                            drawing = true
                        }
                    }
                    ctx.stroke()
                }
            }
        }
    }
}
