import QtQuick
import Zirah.Ui

// Where the apps went: each app's ribbon goes through an opening in Zirah's
// wall to the place it went to; what was stopped ends at the wall. Wider is
// more, but not to scale (the browser would hide the rest).
Item {
    id: flow
    property var went: ({})
    property var stopped: null               // {n, title, text}, or none when it isn't counted
    readonly property var apps: went.apps || []
    readonly property var places: went.places || []
    readonly property real leftW: Math.round(Math.max(196, Math.min(250, width * 0.2 * Theme.fs(13) / 13)))
    readonly property real rightW: Math.round(Math.max(236, Math.min(330, width * 0.265 * Theme.fs(13) / 13)))
    readonly property real wallX: Math.round(leftW + (width - leftW - rightW) * 0.526)
    readonly property real endX: width - rightW
    // The last strip of the wall is for what was stopped
    readonly property real foot: stopped && stopped.n > 0 ? 44 : 8
    readonly property real appStep: Math.min(44, (height - foot) / Math.max(1, apps.length + (went.more ? 0.6 : 0)))
    readonly property real placeStep: Math.min(44, (height - 8) / Math.max(1, places.length))
    // What a place's two lines need: Urdu's and Pashto's letters stand taller
    readonly property real placeNeed: Math.max(31.6, probe.implicitHeight + 2)
    Column {
        id: probe
        visible: false
        Text { text: flow.places.length > 0 ? flow.places[0].name : ""; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
        Text { text: flow.places.length > 0 ? flow.places[0].text : ""; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
    }
    function appY(i) { return Math.round(appStep * (i + 0.5)) + 2 }
    function placeY(i) { return Math.round(placeStep * (i + 0.5)) + 2 }
    readonly property real biggest: { let m = 1; for (const a of apps) m = Math.max(m, a.bytes); return m }
    function thick(bytes) { return Math.max(3, 25 * Math.min(1, appStep / 33) * Math.pow(Math.max(0, bytes) / biggest, 0.34)) }

    Canvas {
        id: paint
        anchors.fill: parent
        property bool upright: false           // in a window read from the right it runs the other way, like the rest
        // (a canvas only paints anew when told to)
        readonly property string now: [flow.width, flow.height, Theme.t.style, WeekLook.dk, WeekLook.ink, WeekLook.paper, JSON.stringify(flow.went), JSON.stringify(flow.stopped)].join()
        onNowChanged: requestPaint()
        onPaint: {
            const g = getContext("2d")
            g.reset()
            const L = WeekLook, mono = L.mono, x1 = flow.leftW, xw = flow.wallX, x2 = flow.endX
            const opens = []
            const per = {}
            for (const p of flow.places) per[p.app] = (per[p.app] || 0) + 1
            const used = {}
            const c = (xw - x1) * 0.62, e = (x2 - xw) * 0.62
            flow.places.forEach((p, b) => {
                const n = used[p.app] = (used[p.app] || 0) + 1
                const h = flow.thick(p.bytes) / 2
                const a1 = flow.appY(p.app) + (per[p.app] > 1 ? (n - 1.5) * 8 : 0), a3 = flow.placeY(b), a2 = (a1 + a3) / 2
                opens.push([a2 - h - 3, a2 + h + 3])
                const side = (s, back) => back
                    ? [["l", x2, a3 + s], ["c", x2 - e * 0.5, a3 + s, xw + e * 0.4, a2 + s, xw, a2 + s], ["c", xw - c * 0.4, a2 + s, x1 + c * 0.5, a1 + s, x1, a1 + s]]
                    : [["m", x1, a1 + s], ["c", x1 + c * 0.5, a1 + s, xw - c * 0.4, a2 + s, xw, a2 + s], ["c", xw + e * 0.4, a2 + s, x2 - e * 0.5, a3 + s, x2, a3 + s]]
                g.beginPath()
                for (const q of side(-h, false).concat(side(h, true))) {
                    if (q[0] === "m") g.moveTo(q[1], q[2])
                    else if (q[0] === "l") g.lineTo(q[1], q[2])
                    else g.bezierCurveTo(q[1], q[2], q[3], q[4], q[5], q[6])
                }
                g.closePath()
                const hue = L.ribbons[p.app % L.ribbons.length]
                if (mono) {
                    // One ink: what's worth a look is solid, the others are outlined and hatched
                    if (p.odd) { g.fillStyle = L.ink; g.fill() }
                    else {
                        g.fillStyle = L.paper; g.fill()
                        g.save(); g.clip()
                        g.fillStyle = L.ink
                        const top = Math.min(a1, a3) - h, end = Math.max(a1, a3) + h
                        for (let y = Math.floor(top); y < end; y += 2) for (let x = Math.floor(x1) + (y % 4 ? 2 : 0); x < x2; x += 4) g.fillRect(x, y, 1.2, 1.2)
                        g.restore()
                        g.strokeStyle = L.ink; g.lineWidth = 0.8; g.stroke()
                    }
                } else {
                    g.globalAlpha = p.odd ? 0.95 : L.dk ? 0.62 : 0.5
                    g.fillStyle = p.odd ? L.oddFill : L.dk || L.classic ? L.hue(hue).mid : hue
                    g.fill()
                    g.globalAlpha = 1
                }
            })
            // What was stopped, from the apps it came from, the most first
            if (flow.foot > 8) {
                const from = flow.apps.map((a, i) => ({ i: i, n: a.stopped })).filter(a => a.n > 0).sort((a, b) => b.n - a.n).slice(0, 3).sort((a, b) => a.i - b.i)
                let most = 1, total = 0
                for (const a of from) most = Math.max(most, a.n)
                const lines = from.map(a => Math.max(2, Math.round(9 * Math.sqrt(a.n / most))))
                for (const l of lines) total += l
                const step = Math.min(2.4, 30 / Math.max(1, total))
                let y = flow.height - 4 - (total - 1) * step - (lines.length - 1) * 4
                g.strokeStyle = L.noInk; g.fillStyle = L.noInk; g.lineWidth = 1
                from.forEach((a, k) => {
                    const start = flow.appY(a.i) + Math.max(8, flow.thick(flow.apps[a.i].bytes) / 2 + 2)
                    for (let j = 0; j < lines[k]; ++j, y += step) {
                        g.globalAlpha = mono ? 0.8 : 0.55
                        g.beginPath(); g.moveTo(x1, start + j * 0.5)
                        g.bezierCurveTo(x1 + (xw - x1) * 0.44, start + j * 0.5 + 6, xw - (xw - x1) * 0.47, y, xw - 13, y)
                        g.stroke()
                        g.globalAlpha = 1
                        g.beginPath(); g.arc(xw - 13, y, 1.7, 0, 2 * Math.PI); g.fill()
                    }
                    y += 4
                })
            }
            // The wall, with an opening for each
            opens.sort((a, b) => a[0] - b[0])
            let at = 0
            g.fillStyle = L.wall
            for (const o of opens.concat([[flow.height, flow.height]])) {
                if (o[0] - at > 1) g.fillRect(xw - 8, at, 16, o[0] - at)
                at = Math.max(at, o[1])
            }
        }
    }

    Repeater {
        model: flow.apps
        delegate: Item {
            id: app
            required property var modelData
            required property int index
            y: flow.appY(index) - 13; width: flow.leftW - 12; height: 26
            AppPic { id: pic; size: 26; key: app.modelData.key; icon: app.modelData.icon; name: app.modelData.name }
            Text {
                anchors { left: pic.right; leftMargin: 9; right: sum.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                text: app.modelData.name; textFormat: Text.PlainText; elide: Text.ElideRight
                color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            }
            Text {
                id: sum
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                text: app.modelData.size
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
            Accessible.role: Accessible.StaticText
            Accessible.name: app.modelData.name + ", " + app.modelData.size
        }
    }
    Text {
        visible: text !== ""
        x: 35; y: flow.appY(flow.apps.length - 1) + 18
        text: flow.went.more || ""
        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }
    Repeater {
        model: flow.places
        delegate: Column {
            id: place
            required property var modelData
            required property int index
            x: flow.endX + 9; y: flow.placeY(index) - height / 2
            width: flow.rightW - 9
            Text {
                width: parent.width; text: place.modelData.name; textFormat: Text.PlainText; elide: Text.ElideMiddle
                color: place.modelData.odd ? (WeekLook.mono ? WeekLook.ink : WeekLook.warnInk) : Theme.c.text
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: place.modelData.odd ? Font.Bold : Font.DemiBold
            }
            Text {
                visible: text !== ""
                width: parent.width; text: place.modelData.text; textFormat: Text.PlainText; elide: Text.ElideRight
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
            }
        }
    }
    Column {
        visible: flow.foot > 8
        x: flow.wallX + 20; anchors.bottom: parent.bottom; anchors.bottomMargin: 1
        width: flow.endX - x - 8
        Text { width: parent.width; elide: Text.ElideRight; text: flow.stopped ? flow.stopped.title : ""; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
        Text { width: parent.width; elide: Text.ElideRight; text: flow.stopped ? flow.stopped.text : ""; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
    }
}
