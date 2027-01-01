import QtQuick
import Zirah.Ui
import Zirah.Jobs

// The week as a calendar, as on the board: each job where it falls (a job
// that runs every few minutes is one striped band, not dozens of boxes), what
// ran filled in its colour, what's coming dashed, red where one didn't
// finish, paused ones dashed in grey; today tinted with the now line.
Item {
    id: page
    readonly property var t: Theme.t
    readonly property real now: Jobs.nowMs
    property bool showOwn: false
    // Monday of this week
    readonly property real weekStart: {
        const d = new Date(Look.dayStart(now))
        const back = (d.getDay() + 6) % 7
        d.setDate(d.getDate() - back)
        return d.getTime()
    }
    readonly property int todayIndex: Math.floor((Look.dayStart(now) - weekStart) / 86400000 + 0.5)
    readonly property var jobsShown: (Jobs.list || []).filter(j => (j.kind === "yours" || j.kind === "system" || j.kind === "hand" || (showOwn && j.kind === "own")) && !j.loginJob)

    // Per day: [{top, h, label, state, hue, band, icon}]
    function itemsFor(day, hourH) {
        const from = weekStart + day * 86400000, to = from + 86400000
        const out = []
        for (const j of jobsShown) {
            const hue = j.kind === "own" ? "#64748B" : Look.hueFor(j)
            let times = []
            if (j.kind === "own") times = [j.last, j.next].filter(ms => ms >= from && ms < to)
            else times = Jobs.scheduleRuns(j.schedule || {}, from - 1, to - 1)
            const hist = (j.history || []).filter(r => r.start >= from && r.start < to)
            if (times.length === 0 && hist.length === 0) continue
            const all = times.length ? times : hist.map(r => r.start)
            if (all.length > 8) {
                const a = new Date(all[0]), b = new Date(all[all.length - 1])
                out.push({ top: (a.getHours() + a.getMinutes() / 60) * hourH, h: Math.max(18, (b.getHours() + b.getMinutes() / 60 - a.getHours() - a.getMinutes() / 60) * hourH + hourH / 4),
                           label: qsTr("%1, %2").arg(j.name).arg(j.words.toLowerCase()), state: j.paused ? "paused" : "band", hue: hue, band: true, key: j.key })
                continue
            }
            for (const ms of all) {
                const d = new Date(ms)
                const ran = hist.find(r => Math.abs(r.start - ms) < 5 * 60000)
                const past = ms < now
                const state = j.paused ? "paused" : (ran ? (Look.bad(ran.result) ? "bad" : "past") : (past ? "past" : "future"))
                out.push({ top: (d.getHours() + d.getMinutes() / 60) * hourH, h: 17, label: Look.clock(ms) + " " + j.name, state: state, hue: hue, band: false, key: j.key })
            }
        }
        // Bands first (under), then the boxes; boxes don't cover each other
        out.sort((a, b) => (a.band === b.band) ? a.top - b.top : (a.band ? -1 : 1))
        let last = -100
        for (const it of out) if (!it.band) { if (it.top < last + 1) it.top = last + 1; last = it.top + it.h }
        return out
    }

    Column {
        id: col
        x: 22; y: 16
        width: page.width - 44
        height: page.height - 32
        spacing: 11
        Item {
            width: parent.width; height: 46
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text { text: qsTr("This week"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold }
                Text {
                    text: Look.dateText(page.weekStart) + " – " + Look.dateText(page.weekStart + 6 * 86400000)
                    color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
            Segmented {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                options: [{ label: qsTr("24 hours"), value: "next" }, { label: qsTr("Week"), value: "week" }]
                current: "week"
                onPicked: (v) => win.go(v)
            }
        }
        Rectangle {
            id: grid
            width: parent.width
            height: parent.height - 46 - 11 - 20 - 11
            radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
            clip: true
            readonly property real labelW: 44
            readonly property real dayW: (width - labelW) / 7
            readonly property real hourH: (height - 36) / 24
            // Day headings
            Repeater {
                model: 7
                delegate: Item {
                    required property int index
                    x: grid.labelW + index * grid.dayW; width: grid.dayW; height: 36
                    readonly property real ms: page.weekStart + index * 86400000
                    readonly property bool today: index === page.todayIndex
                    Rectangle { width: 1; height: grid.height; color: Look.line }
                    Row {
                        anchors.centerIn: parent
                        spacing: 6
                        Text { anchors.verticalCenter: parent.verticalCenter; text: Look.dayNames[new Date(parent.parent.ms).getDay()]; color: parent.parent.today ? Theme.c.text : Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: parent.parent.today ? Font.Bold : Font.Medium }
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.max(22, dayNum.implicitWidth + 8); height: 22; radius: Look.square ? 0 : 11
                            color: parent.parent.today ? Look.nowInk : "transparent"
                            Text { id: dayNum; anchors.centerIn: parent; text: new Date(parent.parent.parent.ms).getDate(); color: parent.parent.parent.today ? (Look.mono ? Look.paper : "#FFFFFF") : Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        }
                    }
                }
            }
            Rectangle { y: 36; width: parent.width; height: 1; color: Look.line }
            // Hours
            Repeater {
                model: [3, 6, 9, 12, 15, 18, 21]
                delegate: Item {
                    required property int modelData
                    y: 36 + modelData * grid.hourH; width: grid.width
                    Rectangle { x: grid.labelW; width: parent.width - grid.labelW; height: 1; color: Look.line; opacity: modelData % 6 ? 0.55 : 1 }
                    Text { anchors.right: parent.left; anchors.rightMargin: -grid.labelW + 7; anchors.verticalCenter: parent.top; text: modelData + ":00"; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                }
            }
            // The days' jobs
            Repeater {
                model: 7
                delegate: Item {
                    id: dayCol
                    required property int index
                    x: grid.labelW + index * grid.dayW; y: 37
                    width: grid.dayW; height: grid.height - 37
                    readonly property bool today: index === page.todayIndex
                    Rectangle { anchors.fill: parent; anchors.leftMargin: 1; color: dayCol.today ? (Look.mono ? "transparent" : Look.rgba("#EA580C", Look.dark ? 0.08 : 0.045)) : "transparent" }
                    Repeater {
                        id: dayItems
                        model: page.itemsFor(dayCol.index, grid.hourH)
                        delegate: Rectangle {
                            id: chip
                            required property var modelData
                            readonly property var hero: Look.heroOf(modelData.hue)
                            // A band's words stop above the first job inside it (in a short
                            // window an hour is a line: the rest is cut short, in full in the tip)
                            readonly property real room: {
                                let r = modelData.h
                                if (modelData.band)
                                    for (const o of dayItems.model)
                                        if (!o.band && o.top >= modelData.top && o.top - modelData.top < r) r = o.top - modelData.top
                                return r
                            }
                            x: modelData.band ? 2 : 4; width: parent.width - (modelData.band ? 4 : 8)
                            y: modelData.top; height: modelData.h
                            radius: Look.square ? 0 : (modelData.band ? 5 : 4)
                            clip: true
                            color: modelData.state === "bad" ? Look.tone("bad").fill
                                 : modelData.state === "past" ? (Look.mono ? Look.ink : (Look.dark ? Look.rgba(modelData.hue, 0.42) : hero.soft))
                                 : modelData.band ? (Look.mono ? Look.paper : Look.rgba(modelData.hue, Look.dark ? 0.16 : 0.08))
                                 : Look.cardSolid
                            border.width: modelData.state === "past" || modelData.state === "bad" ? (Look.dark || Look.mono ? 0 : 1) : 1.5
                            border.color: modelData.state === "paused" ? Look.tone("none").fill : (Look.mono ? Look.ink : (modelData.state === "past" ? hero.border : hero.mid))
                            // Bands are striped: one line per run
                            Repeater {
                                model: chip.modelData.band ? Math.floor(chip.height / (grid.hourH / 4)) : 0
                                delegate: Rectangle { required property int index; y: index * grid.hourH / 4; width: chip.width; height: 1; color: Look.mono ? Look.ink : Look.rgba(chip.modelData.hue, Look.dark ? 0.45 : 0.3) }
                            }
                            Row {
                                x: 5; y: chip.modelData.band ? 3 : (chip.height - height) / 2
                                width: parent.width - 8
                                spacing: 4
                                PathIcon {
                                    visible: chip.modelData.band || chip.modelData.state === "bad" || chip.modelData.state === "paused"
                                    anchors.verticalCenter: chip.modelData.band ? undefined : parent.verticalCenter
                                    path: Look.icons[chip.modelData.state === "bad" ? "warn" : (chip.modelData.state === "paused" ? "pause" : "repeat")]
                                    size: 10; lineWidth: 2.6
                                    color: label.color
                                }
                                Text {
                                    id: label
                                    width: parent.width - 14
                                    text: chip.modelData.label
                                    elide: Text.ElideRight
                                    wrapMode: chip.modelData.band ? Text.Wrap : Text.NoWrap
                                    maximumLineCount: chip.modelData.band ? Math.max(1, Math.min(3, Math.floor((chip.room - 3) / (Theme.fs(10.5) * 1.25)))) : 1
                                    color: chip.modelData.state === "bad" ? "#FFFFFF" : chip.modelData.state === "paused" ? Theme.c.muted
                                         : chip.modelData.state === "past" ? (Look.mono ? Look.paper : (Look.dark ? "#FFFFFF" : chip.hero.ink)) : (Look.mono ? Look.ink : (Look.dark ? Look.mix(chip.modelData.hue, "#FFFFFF", 0.5) : chip.hero.ink))
                                    font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
                                }
                            }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.openJob(chip.modelData.key) }
                        }
                    }
                    Rectangle {
                        visible: dayCol.today
                        y: (new Date(page.now).getHours() + new Date(page.now).getMinutes() / 60) * grid.hourH
                        x: -4; width: parent.width + 4; height: 2
                        color: Look.nowInk
                        Rectangle { y: -3.5; width: 9; height: 9; radius: Look.square ? 0 : 4.5; color: Look.nowInk }
                    }
                }
            }
        }
        Row {
            width: parent.width; height: 20
            spacing: 16
            Repeater {
                model: [{ label: qsTr("Ran"), fill: Look.mono ? Look.ink : Look.heroOf("#EA580C").soft, line: Look.heroOf("#EA580C").border, dash: false },
                        { label: qsTr("Coming"), fill: Look.cardSolid, line: Look.heroOf("#EA580C").mid, dash: true },
                        { label: qsTr("Didn’t finish"), fill: Look.tone("bad").fill, line: "transparent", dash: false },
                        { label: qsTr("Paused"), fill: Look.cardSolid, line: Look.tone("none").fill, dash: true }]
                delegate: Row {
                    required property var modelData
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 16; height: 11; radius: Look.square ? 0 : 3; color: modelData.fill; border.width: 1.5; border.color: Look.mono ? Look.ink : modelData.line }
                    Text { text: modelData.label; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
            Item { width: 1; height: 1 }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: page.showOwn ? qsTr("Hide Zirah’s own") : qsTr("Show Zirah’s own")
                color: Look.accent; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.run("showOwn") }
            }
        }
    }
}
