// sonde-template
// description: Sonde's events as they happen, one lane per source (per category for the log), stalls as bars; starts with the recent past.
// param: sources = []  the event sources to show; all if empty
// param: minLevel = "debug"  the lowest level shown: debug, info, notice, warning, error, critical
// param: seconds = 30  how much history to show
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts

ApplicationWindow {
    id: root

    readonly property var levels: ["debug", "info", "notice", "warning", "error", "critical",
                                   "alert", "emergency"]
    readonly property var levelColours: ["#9e9e9e", "#4fc3f7", "#4db6ac", "#ffb74d", "#e57373",
                                         "#e53935", "#c62828", "#b71c1c"]
    readonly property real seconds: Math.max(1, sonde.params.seconds)
    readonly property int minLevel: Math.max(0, levels.indexOf(String(sonde.params.minLevel)))
    readonly property int laneHeight: 22
    readonly property int labelWidth: 150

    // What it has seen, for an agent (object_inspect on the window) and the tests.
    property int eventCount: 0
    property var lanes: [] // lane names, in the order they first had an event
    property var events: [] // [{t, lane, level, message, blockedMs}], oldest first
    property var hovered: null

    // Adds event e (as sonde.event or sonde.recentEvents() gives it), if it passes the settings.
    function add(e) {
        const sources = sonde.params.sources
        if (sources.length > 0 && sources.indexOf(e.source) < 0)
            return
        const level = Math.max(0, levels.indexOf(e.level))
        if (level < minLevel)
            return
        const lane = e.source === "log" && e.category ? "log: " + e.category : e.source
        if (lanes.indexOf(lane) < 0)
            lanes = lanes.concat([lane])
        const data = e.data || {}
        events.push({
            t: e.timestamp ? Date.parse(e.timestamp) : Date.now(),
            lane: lane,
            level: level,
            message: e.message,
            blockedMs: e.source === "stalls" && data.blockedMs ? data.blockedMs : 0
        })
        eventCount++
    }

    width: 760
    height: Math.min(600, 90 + Math.max(3, lanes.length) * laneHeight)
    title: "Timeline"

    Component.onCompleted: {
        for (const e of sonde.recentEvents(root.seconds))
            add(e)
        canvas.requestPaint()
    }

    Connections {
        target: sonde
        function onEvent(e) {
            root.add(e)
        }
    }

    // Scrolls, and forgets what has scrolled out.
    Timer {
        interval: 100
        running: true
        repeat: true
        onTriggered: {
            const oldest = Date.now() - root.seconds * 1000
            while (root.events.length > 0 && root.events[0].t < oldest)
                root.events.shift()
            canvas.requestPaint()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 6

        Canvas {
            id: canvas
            Layout.fillWidth: true
            Layout.fillHeight: true

            function timeX(t) {
                const span = root.seconds * 1000
                return root.labelWidth + (width - root.labelWidth - 4) * (1 - (Date.now() - t) / span)
            }

            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                ctx.fillStyle = "#1e1e1e"
                ctx.fillRect(0, 0, width, height)
                ctx.font = "11px sans-serif"
                for (let i = 0; i < root.lanes.length; ++i) {
                    const top = i * root.laneHeight
                    ctx.fillStyle = i % 2 ? "#232323" : "#272727"
                    ctx.fillRect(0, top, width, root.laneHeight)
                    ctx.fillStyle = "#bdbdbd"
                    ctx.fillText(root.lanes[i], 4, top + 15)
                }
                for (const e of root.events) {
                    const lane = root.lanes.indexOf(e.lane)
                    const top = lane * root.laneHeight + 3
                    ctx.fillStyle = root.levelColours[e.level]
                    if (e.blockedMs > 0) {
                        const x0 = Math.max(root.labelWidth, timeX(e.t - e.blockedMs))
                        ctx.fillRect(x0, top, Math.max(2, timeX(e.t) - x0), root.laneHeight - 6)
                    } else {
                        ctx.fillRect(timeX(e.t) - 1, top, 3, root.laneHeight - 6)
                    }
                }
                ctx.fillStyle = "#9e9e9e"
                ctx.fillText("-" + root.seconds + " s", root.labelWidth, height - 4)
                ctx.fillText("now", width - 26, height - 4)
            }

            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                onPositionChanged: mouse => {
                    const lane = root.lanes[Math.floor(mouse.y / root.laneHeight)]
                    let best = null
                    let distance = 8
                    for (const e of root.events) {
                        if (e.lane !== lane)
                            continue
                        const d = e.blockedMs > 0 && mouse.x >= canvas.timeX(e.t - e.blockedMs)
                                && mouse.x <= canvas.timeX(e.t) ? 0 : Math.abs(canvas.timeX(e.t) - mouse.x)
                        if (d <= distance) {
                            distance = d
                            best = e
                        }
                    }
                    root.hovered = best
                }
                onExited: root.hovered = null
            }
        }

        Label {
            Layout.fillWidth: true
            Layout.preferredHeight: 36
            wrapMode: Text.Wrap
            elide: Text.ElideRight
            maximumLineCount: 2
            text: root.hovered
                  ? new Date(root.hovered.t).toLocaleTimeString(Qt.locale(), "HH:mm:ss.zzz") + "  "
                    + root.hovered.lane + ": " + root.hovered.message
                  : root.eventCount + " event(s); point at one to read it"
        }
    }
}
