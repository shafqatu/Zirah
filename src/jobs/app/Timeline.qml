import QtQuick
import Zirah.Ui
import Zirah.Jobs

// The next 24 hours (and the last 6) as lanes, one per job: what ran (green,
// red if it didn't finish), what's coming (rings in the job's colour; ticks
// for jobs that run every few minutes), night shaded, and the now line.
Item {
    id: tl
    property real now: Jobs.nowMs
    property real back: 6 * 3600000
    property real ahead: 24 * 3600000
    readonly property real start: now - back
    readonly property real end: now + ahead
    readonly property real labelW: 150
    readonly property real laneH: 23
    readonly property real trackW: width - labelW
    readonly property var t: Theme.t
    signal openJob(string key)

    function xOf(ms) { return labelW + (ms - start) / (end - start) * trackW }

    // The lanes: jobs with something in the window, soonest first; Zirah's own as one lane
    readonly property var lanes: {
        const list = Jobs.list || []
        const out = []
        const own = []
        for (const j of list) {
            if (j.kind === "own" || j.kind === "hand") {
                if (j.kind === "own") { if (j.last > start) own.push({ ms: j.last, past: true }); if (j.next > now && j.next < end) own.push({ ms: j.next, past: false }) }
                continue
            }
            if (j.paused || j.loginJob) continue
            const past = (j.history || []).filter(r => r.start > start && r.start <= now).map(r => ({ ms: r.start, past: true, bad: Look.bad(r.result) }))
            const future = Jobs.runs(j.key, now, end).map(ms => ({ ms: ms, past: false }))
            if (j.running) past.push({ ms: now, past: true, running: true })
            if (past.length + future.length === 0) continue
            out.push({ job: j, runs: past.concat(future), first: future.length ? future[0].ms : end + 1 })
        }
        out.sort((a, b) => a.first - b.first)
        const lanesOut = out.slice(0, 7)
        if (own.length) lanesOut.push({ job: { key: "", name: qsTr("Zirah’s own"), kind: "own" }, runs: own, first: 0, own: true })
        return lanesOut
    }
    implicitHeight: 18 + Math.max(1, lanes.length) * laneH

    // Hours, every three, with the day's name at midnight
    readonly property var ticks: {
        const out = []
        const d = new Date(start)
        d.setMinutes(0, 0, 0)
        d.setHours(d.getHours() + (3 - d.getHours() % 3) % 3)
        if (d.getTime() <= start) d.setHours(d.getHours() + 3)
        for (let ms = d.getTime(); ms < end; ms += 3 * 3600000) {
            const h = new Date(ms).getHours()
            out.push({ ms: ms, label: h === 0 ? Look.dayNames[new Date(ms).getDay()] : h + ":00", midnight: h === 0 })
        }
        return out
    }
    // The night inside the window: 22:00 to 7:00
    readonly property var night: {
        const d = new Date(now)
        d.setHours(22, 0, 0, 0)
        let a = d.getTime()
        if (a - 9 * 3600000 > now) a -= 86400000   // still last night
        const b = a + 9 * 3600000
        return { a: Math.max(a, start), b: Math.min(b, end) }
    }

    // Under the lanes: night, hour lines
    Rectangle {
        x: tl.xOf(tl.night.a); y: 18
        width: Math.max(0, tl.xOf(tl.night.b) - x); height: tl.height - 18
        visible: tl.night.b > tl.night.a
        radius: Look.square ? 0 : 4
        color: Look.mono ? "transparent" : (Look.dark ? Qt.rgba(0, 0, 0, 0.28) : (Look.classic ? Look.rgba("#1F2330", 0.1) : Look.rgba("#1E2952", 0.07)))
        border.width: Look.mono ? 1 : 0
        border.color: Look.ink
        Row {
            anchors.right: parent.right; anchors.rightMargin: 6; anchors.bottom: parent.bottom; anchors.bottomMargin: 3
            spacing: 4
            PathIcon { path: Look.icons.moon; size: 11; lineWidth: 2; color: Theme.c.muted }
            Text { text: qsTr("Night"); color: Theme.c.muted; font.family: tl.t.font; font.pixelSize: Theme.fs(10.5) }
        }
    }
    Repeater {
        model: tl.ticks
        delegate: Item {
            required property var modelData
            x: tl.xOf(modelData.ms); y: 0
            width: 1; height: tl.height
            Rectangle { y: 18; width: 1; height: parent.height - 18; color: Look.line; opacity: modelData.midnight ? 1 : 0.7 }
            Text {
                anchors.horizontalCenter: parent.left
                y: 1
                text: modelData.label
                color: modelData.midnight ? Theme.c.text : Theme.c.muted
                font.family: tl.t.font; font.pixelSize: Theme.fs(10.5); font.weight: modelData.midnight ? Font.Bold : Font.Normal
            }
        }
    }

    Column {
        y: 18
        width: tl.width
        Repeater {
            model: tl.lanes
            delegate: Item {
                id: lane
                required property var modelData
                required property int index
                readonly property var job: modelData.job
                readonly property color hue: modelData.own ? "#64748B" : Look.hueFor(job)
                readonly property bool many: modelData.runs.length > 14
                width: tl.width; height: tl.laneH
                Rectangle { x: tl.labelW; width: tl.trackW; height: 1; color: Look.line }
                Row {
                    width: tl.labelW - 8; height: parent.height
                    spacing: 7
                    Rectangle { width: 9; height: 9; anchors.verticalCenter: parent.verticalCenter; radius: Look.square ? 0 : 2; color: Look.mono ? Look.ink : (lane.modelData.own ? Look.tone("none").fill : Look.heroOf(lane.hue).mid) }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 16 - (badge.visible ? badge.width + 7 : 0)
                        elide: Text.ElideRight
                        text: lane.job.name
                        color: Theme.c.text; font.family: tl.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
                    }
                    Rectangle {
                        id: badge
                        readonly property var w: Look.whereTag(lane.job)
                        visible: w.letter !== "" && lane.modelData.own !== true
                        anchors.verticalCenter: parent.verticalCenter
                        width: 14; height: 14; radius: Look.square || Look.classic ? 0 : 7
                        color: Look.mono ? Look.ink : w.letterBg
                        Text { anchors.centerIn: parent; text: badge.w.letter; color: Look.mono ? Look.paper : "#FFFFFF"; font.family: tl.t.font; font.pixelSize: Theme.fs(9); font.weight: Font.Bold }
                    }
                    MouseArea { width: parent.width; height: parent.height; visible: lane.modelData.own !== true; cursorShape: Qt.PointingHandCursor; onClicked: tl.openJob(lane.job.key) }
                }
                Repeater {
                    model: lane.modelData.runs
                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool tick: lane.many && !modelData.running
                        readonly property bool small: lane.modelData.own === true
                        readonly property real s: tick ? 3 : (small ? 7 : (modelData.past ? 9 : 11))
                        x: tl.xOf(modelData.ms) - width / 2
                        width: s; height: tick ? 12 : s
                        anchors.verticalCenter: parent.verticalCenter
                        radius: tick ? 1 : (Look.mono && modelData.bad ? 0 : s / 2)
                        rotation: Look.mono && modelData.bad ? 45 : 0
                        color: modelData.running ? Look.accentFill
                             : modelData.past ? (modelData.bad ? Look.tone("bad").fill : (small ? Look.tone("none").fill : (Look.mono ? Look.ink : Look.tone("ok").fill)))
                             : (tick ? "transparent" : Look.paper)
                        border.width: modelData.past && !modelData.running ? 0 : (tick ? 1.5 : (small ? 1.5 : 2.5))
                        border.color: Look.mono ? Look.ink : (small ? Look.tone("none").fill : Look.heroOf(lane.hue).mid)
                    }
                }
                // A word about the lane, after its last run
                Tag {
                    readonly property string say: lane.modelData.own ? "" : (lane.many ? (lane.job.words || "").split(",")[0].toLowerCase() : (lane.job.wake ? qsTr("wakes the computer") : (lane.job.where === "container" ? qsTr("in %1").arg(lane.job.target) : (lane.job.startupJob ? qsTr("at start-up") : (lane.job.catchUp && lane.modelData.runs.length <= 2 ? qsTr("catches up if off") : "")))))
                    readonly property real lastX: tl.xOf(lane.modelData.runs[lane.modelData.runs.length - 1].ms) + 10
                    visible: say !== "" && lastX + implicitWidth < tl.width
                    x: lastX; anchors.verticalCenter: parent.verticalCenter
                    height: 16
                    kind: "info"
                    fontSize: 10
                    text: say
                    icon: lane.many ? "repeat" : (lane.job.wake ? "wake" : (lane.job.where === "container" ? "box" : "restart"))
                }
            }
        }
    }

    // Now
    Rectangle {
        x: tl.xOf(tl.now) - 1; y: 14
        width: 2; height: tl.height - 12
        color: Look.nowInk
        Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: -3; width: 8; height: 8; radius: Look.square ? 0 : 4; color: Look.nowInk }
    }
    Text {
        visible: tl.lanes.length === 0
        x: tl.labelW; y: 26
        text: qsTr("Nothing runs in these hours.")
        color: Theme.c.muted; font.family: tl.t.font; font.pixelSize: Theme.fs(12.5)
    }
}
