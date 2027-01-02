import QtQuick
import Zirah.Ui
import Zirah.Calendar

// The week (or one day), as on the board: the days along the top, the
// all-day row, then the hours. Events sit in their calendar's colour, side
// by side when they overlap; the red line is now. A second time zone adds a
// second column of hours. Double-click an empty hour for a new event there.
Item {
    id: wv
    property int days: 7
    property double from: 0                 // local midnight of the first day
    property var occ: []
    property double now: 0
    property string zone: ""
    property string selectedKey: ""
    signal openEvent(var o, rect r)
    signal newAt(double start)
    signal pickDay(double secs)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property real hourH: 46
    readonly property real gutter: zone ? 96 : 52
    readonly property real colW: (width - gutter) / days

    readonly property var dayStarts: {
        const out = []
        const d = new Date(from * 1000)
        for (let i = 0; i <= days; i++) out.push(new Date(d.getFullYear(), d.getMonth(), d.getDate() + i).getTime() / 1000)
        return out
    }
    function dayIndex(secs) {
        for (let i = 0; i < days; i++) if (secs >= dayStarts[i] && secs < dayStarts[i + 1]) return i
        return -1
    }
    readonly property int todayIndex: dayIndex(now)
    function hourY(secs, dayStart) {
        const d = new Date(secs * 1000)
        if (secs >= dayStart + 86400 + 7200) return 24 * hourH
        const y = (d.getHours() + d.getMinutes() / 60) * hourH
        return secs > dayStart && y === 0 ? 24 * hourH : y
    }
    function timeText(s) { return Cal.format(s, "HH:mm") }
    // Where the now line is (none: far above), so the hour it's near gives way to its time
    readonly property real nowLineY: todayIndex >= 0 ? hourY(now, dayStarts[todayIndex]) : -1000

    // All-day events (and holidays, birthdays) in rows
    readonly property var allDay: {
        const list = occ.filter(o => o.allDay).slice().sort((a, b) => a.start - b.start || (b.end - b.start) - (a.end - a.start))
        const rows = []
        const out = []
        for (const o of list) {
            let a = -1, b = -1
            for (let i = 0; i < days; i++) {
                if (o.end > dayStarts[i] && o.start < dayStarts[i + 1]) { if (a < 0) a = i; b = i }
            }
            if (a < 0) continue
            let r = 0
            while (rows[r] !== undefined && rows[r] >= a) r++
            rows[r] = b
            out.push({ o: o, a: a, b: b, row: r })
        }
        return out
    }
    readonly property int allDayRows: Math.max(1, allDay.reduce((m, x) => Math.max(m, x.row + 1), 0))

    // Timed events, per day, side by side where they overlap
    readonly property var blocks: {
        const out = []
        for (let i = 0; i < days; i++) {
            const ds = dayStarts[i], de = dayStarts[i + 1]
            const segs = []
            for (const o of occ) {
                if (o.allDay) continue
                const s = Math.max(o.start, ds), e = Math.min(Math.max(o.end, o.start + 900), de)
                if (e <= s) continue
                const y1 = hourY(s, ds), y2 = Math.max(y1 + 20, e >= de ? 24 * hourH : hourY(e, ds))
                segs.push({ o: o, day: i, y1: y1, y2: y2 })
            }
            segs.sort((a, b) => a.y1 - b.y1 || (b.y2 - b.y1) - (a.y2 - a.y1))
            let cluster = [], clusterEnd = -1
            const flush = () => {
                const cols = []
                for (const s of cluster) {
                    let k = 0
                    while (cols[k] !== undefined && cols[k] > s.y1 + 1) k++
                    cols[k] = s.y2
                    s.col = k
                }
                for (const s of cluster) { s.cols = cols.length; out.push(s) }
                cluster = []
            }
            for (const s of segs) {
                if (cluster.length && s.y1 >= clusterEnd - 1) flush()
                cluster.push(s)
                clusterEnd = Math.max(clusterEnd, s.y2)
                if (cluster.length === 1) clusterEnd = s.y2
            }
            if (cluster.length) flush()
        }
        return out
    }
    function scrollToMorning() {
        // The working day from 07:30; today, the hours around now when it's earlier or later than that
        const nowY = todayIndex >= 0 ? hourY(now, dayStarts[todayIndex]) : -1
        const target = nowY < 0 ? 7.5 * hourH : nowY < 7.5 * hourH ? Math.max(0, nowY - hourH)
                     : nowY > 10.5 * hourH ? nowY - 3 * hourH : 7.5 * hourH
        flick.contentY = Math.max(0, Math.min(target, flick.contentHeight - flick.height))
    }
    onFromChanged: Qt.callLater(scrollToMorning)
    Component.onCompleted: Qt.callLater(scrollToMorning)

    // ---- the days along the top ----
    Item {
        id: head
        width: parent.width; height: 48
        Text {
            visible: wv.zone !== ""
            x: 2; width: 42; anchors.bottom: parent.bottom; anchors.bottomMargin: 5
            horizontalAlignment: Text.AlignRight
            text: qsTr("Here"); color: wv.c.muted; font.family: wv.t.font; font.pixelSize: Theme.fs(9.5)
        }
        Text {
            visible: wv.zone !== ""
            x: 46; width: 44; anchors.bottom: parent.bottom; anchors.bottomMargin: 5
            horizontalAlignment: Text.AlignRight; elide: Text.ElideRight
            text: Cal.cityOf(wv.zone); color: Look.mono ? "#000000" : Look.hue("#0891B2").ink
            font.family: wv.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.Bold
        }
        Repeater {
            model: wv.days
            delegate: Item {
                id: dh
                required property int index
                readonly property double secs: wv.dayStarts[index]
                readonly property bool today: index === wv.todayIndex
                x: wv.gutter + index * wv.colW; width: wv.colW; height: head.height
                Row {
                    anchors.centerIn: parent
                    spacing: 6
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: Cal.format(dh.secs, wv.days === 1 ? "dddd" : "ddd")
                        color: dh.today ? (Look.mono ? "#000000" : Look.accent) : wv.c.muted
                        font.family: wv.t.font; font.pixelSize: Theme.fs(11.5); font.weight: dh.today ? Font.DemiBold : Font.Normal
                    }
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.max(28, num.implicitWidth + 10); height: 28; radius: Look.square ? 0 : 14
                        color: dh.today ? (Look.mono ? "#000000" : wv.t.accent) : "transparent"
                        Text {
                            id: num
                            anchors.centerIn: parent
                            text: Cal.format(dh.secs, wv.days === 1 ? "d MMMM" : "d")
                            color: dh.today ? (Look.mono ? "#FFFFFF" : wv.t.onAccent) : wv.c.text
                            font.family: wv.t.font; font.pixelSize: Theme.fs(14); font.weight: dh.today ? Font.Bold : Font.Normal
                        }
                    }
                }
                MouseArea { anchors.fill: parent; cursorShape: wv.days > 1 ? Qt.PointingHandCursor : Qt.ArrowCursor; onClicked: if (wv.days > 1) wv.pickDay(dh.secs) }
            }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
    }

    // ---- all day ----
    Item {
        id: allDayRow
        anchors.top: head.bottom
        width: parent.width; height: Math.min(4, wv.allDayRows) * 21 + 8
        clip: true
        Rectangle {
            visible: wv.todayIndex >= 0
            x: wv.gutter + wv.todayIndex * wv.colW; width: wv.colW; height: parent.height
            color: Look.todayBg
        }
        Text {
            x: 6; y: 8
            width: wv.gutter - 8; elide: Text.ElideRight   // (in its own column, not on the first day's events)
            text: qsTr("all day"); color: wv.c.muted; font.family: wv.t.font; font.pixelSize: Theme.fs(10)
        }
        Repeater {
            model: wv.allDay
            delegate: Rectangle {
                id: ad
                required property var modelData
                readonly property var o: modelData.o
                readonly property bool picked: o.key === wv.selectedKey
                readonly property var col: Look.ev(o.color, picked)
                visible: modelData.row < 4
                x: wv.gutter + modelData.a * wv.colW + 2
                y: 4 + modelData.row * 21
                width: (modelData.b - modelData.a + 1) * wv.colW - 4; height: 18
                radius: Look.boxR
                color: col.bg
                border.width: 1; border.color: col.border
                Row {
                    x: 6; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 10
                    spacing: 5
                    PathIcon {
                        visible: ad.o.kind === "birthday" || ad.o.kind === "holiday"
                        anchors.verticalCenter: parent.verticalCenter
                        size: 11; lineWidth: 2.4
                        path: ad.o.kind === "birthday" ? Look.icons.cake : Look.icons.flag
                        color: ad.col.ink
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 16
                        elide: Text.ElideRight
                        text: ad.o.summary + (ad.o.expected ? qsTr(" (expected)") : "")
                        color: ad.col.ink; font.family: wv.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
                    }
                }
                MouseArea {
                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                    onClicked: wv.openEvent(ad.o, ad.mapToItem(null, 0, 0, ad.width, ad.height))
                }
                Accessible.role: Accessible.Button
                Accessible.name: o.summary
            }
        }
        Text {
            visible: wv.allDayRows > 4
            anchors.right: parent.right; anchors.rightMargin: 6; anchors.bottom: parent.bottom
            text: qsTr("+%1 more rows").arg(wv.allDayRows - 4)
            color: wv.c.muted; font.family: wv.t.font; font.pixelSize: Theme.fs(9.5)
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
    }

    // ---- the hours ----
    Flickable {
        id: flick
        anchors.top: allDayRow.bottom; anchors.bottom: parent.bottom
        width: parent.width
        contentHeight: 24 * wv.hourH + 8
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Item {
            id: grid
            width: flick.width; height: flick.contentHeight
            // Weekend and today's columns
            Repeater {
                model: wv.days
                delegate: Rectangle {
                    required property int index
                    readonly property int dow: new Date(wv.dayStarts[index] * 1000).getDay()
                    x: wv.gutter + index * wv.colW; width: wv.colW; height: grid.height
                    color: index === wv.todayIndex ? Look.todayBg : (dow === 0 || dow === 6) && wv.days > 1 ? Look.weekendBg : "transparent"
                }
            }
            Repeater {
                model: 24
                delegate: Item {
                    required property int index
                    y: index * wv.hourH
                    width: grid.width; height: wv.hourH
                    Rectangle { x: wv.gutter; width: parent.width - wv.gutter; height: 1; color: index === 0 ? "transparent" : Look.line }
                    Rectangle { x: wv.gutter; y: wv.hourH / 2; width: parent.width - wv.gutter; height: 1; color: Look.lineSoft; visible: !Look.mono }
                    Text {
                        // (hidden while the now line's time is over it: 01:06 on 01:00)
                        visible: index > 0 && Math.abs(wv.nowLineY - index * wv.hourH) >= 14
                        x: 0; width: 44; y: -7
                        horizontalAlignment: Text.AlignRight
                        text: (index < 10 ? "0" : "") + index + ":00"
                        color: wv.c.muted; font.family: wv.t.font; font.pixelSize: Theme.fs(10)
                    }
                    Text {
                        visible: index > 0 && wv.zone !== ""
                        x: 46; width: 42; y: -7
                        horizontalAlignment: Text.AlignRight
                        text: Cal.format(wv.dayStarts[0] + index * 3600, "HH:mm", wv.zone)
                        color: Look.mono ? "#000000" : Look.hue("#0891B2").ink
                        font.family: wv.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold
                    }
                }
            }
            Repeater {
                model: wv.days
                delegate: Rectangle {
                    required property int index
                    x: wv.gutter + index * wv.colW; width: 1; height: grid.height
                    color: Look.line
                }
            }
            // Double-click an empty hour: a new event there
            MouseArea {
                x: wv.gutter; width: grid.width - wv.gutter; height: grid.height
                onDoubleClicked: (m) => {
                    const i = Math.floor(m.x / wv.colW)
                    const half = Math.floor(m.y / (wv.hourH / 2))
                    const d = new Date(wv.dayStarts[i] * 1000)
                    wv.newAt(new Date(d.getFullYear(), d.getMonth(), d.getDate(), Math.floor(half / 2), (half % 2) * 30).getTime() / 1000)
                }
            }
            Repeater {
                model: wv.blocks
                delegate: Rectangle {
                    id: blk
                    required property var modelData
                    readonly property var o: modelData.o
                    readonly property bool picked: o.key === wv.selectedKey
                    readonly property var col: Look.ev(o.color, picked)
                    readonly property real slot: wv.colW / modelData.cols
                    readonly property bool past: o.end <= wv.now
                    readonly property bool declined: o.myStatus === "DECLINED"
                    readonly property bool waiting: o.myStatus === "NEEDS-ACTION"
                    x: wv.gutter + modelData.day * wv.colW + modelData.col * slot + 2
                    y: modelData.y1 + 1
                    width: slot - 4 + (modelData.col + 1 < modelData.cols ? 2 : 0)
                    height: modelData.y2 - modelData.y1 - 2
                    radius: Look.boxR
                    color: waiting ? (Look.mono ? "#FFFFFF" : Look.paper) : col.bg
                    border.width: 1
                    border.color: col.border
                    opacity: declined ? 0.45 : (past && !picked ? 0.62 : 1)
                    z: picked ? 5 : 1
                    // Not answered yet: a dashed look (stripes down the side)
                    Rectangle {
                        visible: blk.waiting
                        width: 3; height: parent.height - 2; x: 1; y: 1
                        color: Look.mono ? "#000000" : Look.hue(blk.o.color).mid
                    }
                    Rectangle {
                        visible: !blk.waiting && !Look.mono && !blk.picked
                        width: 3; height: parent.height - 2; x: 1; y: 1
                        radius: Look.square ? 0 : 1.5
                        color: Look.hue(blk.o.color).mid
                        opacity: 0.9
                    }
                    Column {
                        x: 7; y: 3
                        width: parent.width - 11
                        spacing: 1
                        Row {
                            width: parent.width
                            spacing: 3
                            Text {
                                width: Math.min(implicitWidth, parent.width - (blk.o.recurring ? 14 : 0))
                                elide: Text.ElideRight
                                text: blk.o.summary || qsTr("(no title)")
                                color: blk.col.ink; font.family: wv.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                                font.strikeout: blk.declined
                            }
                            PathIcon {
                                visible: blk.o.recurring && blk.width > 60
                                anchors.verticalCenter: parent.verticalCenter
                                size: 10; lineWidth: 2.6; path: Look.icons.refresh; color: blk.col.ink
                            }
                        }
                        Text {
                            visible: blk.height > 30
                            width: parent.width; elide: Text.ElideRight
                            text: wv.timeText(blk.o.start) + " – " + wv.timeText(blk.o.end)
                            color: blk.col.ink; opacity: 0.9; font.family: wv.t.font; font.pixelSize: Theme.fs(10)
                        }
                        Text {
                            visible: blk.height > 50 && blk.o.location !== ""
                            width: parent.width; elide: Text.ElideRight
                            text: blk.o.location
                            color: blk.col.ink; opacity: 0.85; font.family: wv.t.font; font.pixelSize: Theme.fs(10)
                        }
                    }
                    MouseArea {
                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        onClicked: wv.openEvent(blk.o, blk.mapToItem(null, 0, 0, blk.width, blk.height))
                    }
                    Accessible.role: Accessible.Button
                    Accessible.name: o.summary + ", " + wv.timeText(o.start) + " – " + wv.timeText(o.end)
                }
            }
            // Now
            Item {
                visible: wv.todayIndex >= 0
                readonly property real ny: wv.todayIndex >= 0 ? wv.hourY(wv.now, wv.dayStarts[wv.todayIndex]) : 0
                y: ny; width: grid.width; z: 8
                Rectangle { x: wv.gutter; width: grid.width - wv.gutter; height: 2; y: -1; color: wv.days > 1 ? Look.nowInk : "transparent"; opacity: 0.35 }
                Rectangle { x: wv.gutter + wv.todayIndex * wv.colW; width: wv.colW; y: -1; height: 2; color: Look.nowInk }
                Rectangle { x: wv.gutter + wv.todayIndex * wv.colW - 5; y: -5; width: 10; height: 10; radius: Look.square ? 0 : 5; color: Look.nowInk }
                Rectangle {
                    x: 2; y: -8; width: 44; height: 16
                    color: Look.mono ? "#FFFFFF" : wv.t.cBg === undefined ? "transparent" : "transparent"
                    Text {
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        text: wv.timeText(wv.now)
                        color: Look.nowInk; font.family: wv.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold
                        style: Look.mono ? Text.Normal : Text.Outline
                        styleColor: Look.mono ? "#FFFFFF" : (Look.dark ? "#1E1E21" : "#FFFFFF")
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: flick.top; anchors.bottom: flick.bottom; anchors.margins: 3; width: 10 }
}
