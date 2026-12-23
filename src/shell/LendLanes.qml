import QtQuick
import Zirah.Ui
import Zirah.Shell

// What was written down while it was lent, on one time line (the Welcome back
// note): which apps were open, what was plugged in, when it was online, and
// when the walls stopped something
Column {
    id: lanes
    property var note: ({})
    property string who: ""
    readonly property double since: Number(note.since || 0)
    readonly property double back: Number(note.back || 0) > 0 ? Number(note.back) : since + Math.max(1, Number(note.minutes || 0)) * 60
    readonly property double span: Math.max(60, back - since)
    readonly property real labelW: 92
    readonly property real laneW: width - labelW
    readonly property bool days: span > 20 * 3600
    spacing: 5

    function xOf(t) { return Math.max(0, Math.min(laneW, (Number(t) - since) / span * laneW)) }
    function tick(t) {
        const d = new Date(t * 1000)
        return days ? d.toLocaleDateString(Qt.locale(), "d MMM") : d.toLocaleTimeString(Qt.locale(), "HH:mm")
    }
    readonly property var ticks: {
        if (since <= 0) return []
        const step = days ? 86400 : span <= 3 * 3600 ? 900 : span <= 8 * 3600 ? 3600 : 3 * 3600
        const out = [since]
        let t = since + step
        if (days) { const d = new Date(since * 1000); t = new Date(d.getFullYear(), d.getMonth(), d.getDate() + 1).getTime() / 1000 }
        for (; t < back && out.length < 12; t += step) out.push(t)
        // (none closer than 44 pixels to the one before or to the end)
        const kept = [since]
        const end = xOf(back)
        for (let i = 1; i < out.length; ++i) {
            const x = xOf(out[i])
            if (x - xOf(kept[kept.length - 1]) >= 44 && end - x >= 44) kept.push(out[i])
        }
        kept.push(back)
        return kept
    }
    // Bars that would cover each other (two apps open at once) go on rows of
    // their own, at most three; any more share the row that's free soonest.
    // (The width a bar's words want is guessed from their length here.)
    function stacked(bars) {
        const ends = []
        return bars.slice().sort((a, b) => Number(a.from) - Number(b.from)).map(b => {
            const natural = Math.max(8, xOf(b.to) - xOf(b.from))
            const w = natural >= 50 && b.text ? Math.max(natural, Math.min(laneW, b.text.length * 6.8 + 14)) : natural
            const x = Math.max(0, Math.min(xOf(b.from), laneW - w))
            let row = ends.findIndex(e => e + 4 <= x)
            if (row < 0) {
                if (ends.length < 3) { row = ends.length; ends.push(0) }
                else row = ends.indexOf(Math.min.apply(null, ends))
            }
            ends[row] = x + w
            return Object.assign({ row: row }, b)
        })
    }
    readonly property var appBars: stacked((note.apps || []).map(a => ({ from: a.from, to: a.to, text: String(a.name || a.app || ""), tone: "info" })))
    readonly property var deviceBars: stacked((note.devices || []).map(d => {
        const k = String(d.kind || "")
        const word = k === "storage" ? qsTr("USB stick") : k === "keyboard" || k === "mouse" || k === "hid" || k === "input" ? qsTr("USB receiver") : qsTr("USB device")
        return { from: d.from, to: d.to || back, tone: d.allowed ? "warn" : "none",
                 text: d.allowed ? qsTr("%1, %2 let it in").arg(word).arg(who) : qsTr("%1, blocked").arg(word) }
    }))
    readonly property var netBars: {
        const net = note.internet || {}
        const spans = net.spans || []
        const sw = note.switches || {}
        const scope = note.kind === "child" ? qsTr("the sites you ticked")
                    : sw.homeDevices === true || (sw.homeDevices === undefined && note.kind === "partner") ? qsTr("with your home devices") : qsTr("internet only")
        const words = [net.network ? String(net.network) : qsTr("Cable or their Wi-Fi"), scope]
        if (Number(net.bytes || 0) > 0) words.push(LendDesk.sizeText(Number(net.bytes)))
        // The words go on the longest span
        let longest = -1, len = -1
        spans.forEach((s, i) => { if (s[1] - s[0] > len) { len = s[1] - s[0]; longest = i } })
        return spans.map((s, i) => ({ from: s[0], to: s[1], tone: "ok", text: i === longest ? words.join(" · ") : "" }))
    }
    readonly property var wallMarks: (note.walls || []).map(w => ({ at: w.at }))

    component Lane: Item {
        id: ln
        property string icon: ""
        property string label: ""
        property var bars: []
        property var marks: []
        // (an inline component doesn't see the file's ids: the lanes come in)
        property var view: null
        readonly property int rows: bars.reduce((m, b) => Math.max(m, Number(b.row || 0) + 1), 1)
        width: view ? view.width : 0
        height: ground.height
        Row {
            y: (26 - height) / 2   // (beside the first row)
            spacing: 7
            PathIcon { size: 14; lineWidth: 2; color: Theme.c.muted; path: ln.icon; anchors.verticalCenter: parent.verticalCenter }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: ln.view.labelW - 24
                elide: Text.ElideRight
                text: ln.label
                color: Theme.c.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        Rectangle {
            id: ground
            x: ln.view.labelW
            width: ln.view.laneW; height: ln.rows * 22 + 4
            radius: LendLook.square ? 0 : 6
            color: LendLook.track
            border.width: LendLook.mono ? 1 : 0; border.color: LendLook.pen
            Repeater {
                model: ln.bars
                delegate: Rectangle {
                    id: bar
                    required property var modelData
                    readonly property var tn: LendLook.tone(modelData.tone)
                    // (a bar long enough to be read is widened to its words, kept inside the lane)
                    readonly property real natural: Math.max(8, ln.view.xOf(modelData.to) - ln.view.xOf(modelData.from))
                    readonly property real wanted: natural >= 50 && modelData.text ? Math.max(natural, Math.min(ground.width, words.implicitWidth + 14)) : natural
                    x: Math.max(0, Math.min(ln.view.xOf(modelData.from), ground.width - wanted))
                    width: wanted
                    y: 3 + Number(modelData.row || 0) * 22; height: 20
                    radius: LendLook.square ? 0 : 5
                    color: tn.soft
                    border.width: 1
                    border.color: LendLook.mono ? LendLook.pen : tn.line
                    clip: true
                    Text {
                        id: words
                        x: 6
                        width: parent.width - 10
                        anchors.verticalCenter: parent.verticalCenter
                        visible: width > 24
                        elide: Text.ElideRight
                        text: bar.modelData.text
                        color: bar.tn.ink
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                    }
                }
            }
            Repeater {
                model: ln.marks
                delegate: Rectangle {
                    required property var modelData
                    readonly property var tn: LendLook.tone("bad")
                    x: Math.max(0, Math.min(ground.width - width, ln.view.xOf(modelData.at) - width / 2))
                    y: 3; width: 14; height: 20
                    radius: LendLook.square ? 0 : 4
                    color: tn.soft
                    border.width: 1
                    border.color: LendLook.mono ? LendLook.pen : tn.line
                }
            }
        }
    }

    Lane { view: lanes; icon: LendLook.layersPath; label: qsTr("Apps"); bars: lanes.appBars }
    Lane { view: lanes; icon: LendLook.usbPath; label: qsTr("Devices"); bars: lanes.deviceBars }
    Lane { view: lanes; icon: LendLook.wifiPath; label: qsTr("Internet"); bars: lanes.netBars }
    Lane { view: lanes; icon: LendLook.shieldPath; label: qsTr("Walls"); marks: lanes.wallMarks }
    // The times under it
    Item {
        width: lanes.width
        height: 16
        Repeater {
            model: lanes.ticks
            delegate: Text {
                required property var modelData
                required property int index
                readonly property bool last: index === lanes.ticks.length - 1
                x: lanes.labelW + Math.max(0, Math.min(lanes.laneW - implicitWidth, lanes.xOf(modelData) - (index === 0 ? 0 : last ? implicitWidth : implicitWidth / 2)))
                text: lanes.tick(modelData)
                color: Theme.c.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
                font.features: { "tnum": 1 }
            }
        }
    }
}
