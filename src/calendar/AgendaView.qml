import QtQuick
import Zirah.Ui
import Zirah.Calendar

// Agenda, as on the board: the coming days as a list with who's going, and
// beside it what's next (with Join), how full the week is, and invitations
// still waiting for an answer. All of it worked out on this computer.
Item {
    id: av
    property double from: 0                // today's midnight: the list starts here
    property var occ: []                   // from Monday of this week to two weeks on
    property double now: 0
    property string selectedKey: ""
    signal openEvent(var o, rect r)
    signal join(string link)
    readonly property var t: Theme.t
    readonly property var c: Theme.c

    function dayStart(s) { const d = new Date(s * 1000); return new Date(d.getFullYear(), d.getMonth(), d.getDate()).getTime() / 1000 }
    function nextDay(s) { const d = new Date(s * 1000); return new Date(d.getFullYear(), d.getMonth(), d.getDate() + 1).getTime() / 1000 }
    readonly property var days: {
        const out = []
        let s = from
        for (let i = 0; i < 15; i++) {
            const e = nextDay(s)
            const items = occ.filter(o => o.end > s && o.start < e && (o.kind !== "event" || o.start >= s || o.allDay || i === 0))
            items.sort((a, b) => (b.allDay - a.allDay) || a.start - b.start)
            if (items.length || i === 0)
                out.push({ secs: s, items: items, label: i === 0 ? qsTr("Today") : i === 1 ? qsTr("Tomorrow") : Cal.format(s, "dddd"),
                           sub: i < 2 ? Cal.format(s, "dddd d MMMM") : Cal.format(s, "d MMMM") + (Cal.parts(s).dow === 1 ? " · " + qsTr("week %1").arg(Cal.isoWeek(s + 43200)) : "") })
            s = e
        }
        return out
    }
    readonly property var next: {
        let best = null
        for (const o of occ) {
            if (o.allDay || o.kind !== "event" || o.end <= now || o.myStatus === "DECLINED") continue
            if (!best || o.start < best.start) best = o
        }
        return best
    }
    readonly property var waiting: occ.filter(o => o.myStatus === "NEEDS-ACTION" && o.end > now)
    // Hours in events each day this week (Monday first)
    readonly property var bars: {
        const today = dayStart(now)
        const d = new Date(today * 1000)
        const monday = new Date(d.getFullYear(), d.getMonth(), d.getDate() - (d.getDay() + 6) % 7).getTime() / 1000
        const out = []
        let s = monday
        for (let i = 0; i < 7; i++) {
            const e = nextDay(s)
            let mins = 0
            for (const o of occ) if (!o.allDay && o.kind === "event" && o.myStatus !== "DECLINED") mins += Math.max(0, Math.min(o.end, e) - Math.max(o.start, s)) / 60
            out.push({ v: Math.round(mins / 30) / 2, d: [qsTr("M", "Monday"), qsTr("T", "Tuesday"), qsTr("W", "Wednesday"), qsTr("T", "Thursday"), qsTr("F", "Friday"), qsTr("S", "Saturday"), qsTr("S", "Sunday")][i], today: s === today })
            s = e
        }
        return out
    }
    readonly property string freeWords: {
        const s = dayStart(now)
        const busy = occ.filter(o => !o.allDay && o.kind === "event" && o.end > s && o.start < nextDay(s) && o.myStatus !== "DECLINED")
                       .map(o => [o.start, o.end]).sort((a, b) => a[0] - b[0])
        const dayFrom = Math.max(now, s + 9 * 3600), dayTo = s + 18 * 3600
        const gaps = []
        let at = dayFrom
        for (const b of busy) {
            if (b[0] - at >= 3600) gaps.push(Cal.format(Math.ceil(at / 900) * 900, "HH:mm") + " – " + Cal.format(b[0], "HH:mm"))
            at = Math.max(at, b[1])
        }
        if (dayTo - at >= 3600) gaps.push(Cal.format(Math.ceil(at / 900) * 900, "HH:mm") + " – " + Cal.format(dayTo, "HH:mm"))
        if (at >= dayTo && !gaps.length) return qsTr("Nothing free today before 18:00.")
        return gaps.length ? qsTr("Free today %1.").arg(gaps.slice(0, 2).join(qsTr(" and "))) : qsTr("Nothing free today before 18:00.")
    }

    // ---- the list ----
    Flickable {
        id: flick
        anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom
        anchors.right: side.left; anchors.rightMargin: 8
        contentHeight: list.implicitHeight + 20
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: list
            x: 16; y: 6
            width: flick.width - 28
            Repeater {
                model: av.days
                delegate: Column {
                    id: day
                    required property var modelData
                    width: list.width
                    Item {
                        width: parent.width; height: 38
                        Row {
                            anchors.bottom: parent.bottom; anchors.bottomMargin: 5; x: 4
                            spacing: 8
                            Text { text: day.modelData.label; color: day.modelData.label === qsTr("Today") ? Look.accent : av.c.text; font.family: av.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                            Text { anchors.baseline: parent.children[0].baseline; text: day.modelData.sub; color: av.c.muted; font.family: av.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
                    }
                    Text {
                        visible: day.modelData.items.length === 0
                        topPadding: 10; bottomPadding: 6; leftPadding: 6
                        text: qsTr("Nothing on.")
                        color: av.c.muted; font.family: av.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Repeater {
                        model: day.modelData.items
                        delegate: Rectangle {
                            id: row
                            required property var modelData
                            readonly property var o: modelData
                            readonly property bool picked: o.key === av.selectedKey
                            readonly property bool isNext: av.next && o.key === av.next.key && av.next.start > av.now
                            readonly property bool onNow: !o.allDay && o.start <= av.now && o.end > av.now
                            width: day.width; height: 46
                            radius: Look.rowR
                            color: picked || isNext ? (Look.mono ? "#FFFFFF" : Look.hue(o.color).wash) : (rowArea.containsMouse ? av.c.hover : "transparent")
                            border.width: (picked || isNext) && (Look.mono || Look.classic) ? 1 : 0
                            border.color: Look.cardBorder
                            opacity: o.end <= av.now ? 0.55 : 1
                            Column {
                                x: 8; anchors.verticalCenter: parent.verticalCenter
                                width: 74
                                Text {
                                    text: row.o.allDay ? qsTr("All day") : Cal.format(row.o.start, "HH:mm")
                                    color: av.c.text; font.family: av.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                                }
                                Text {
                                    visible: !row.o.allDay
                                    text: Cal.format(row.o.end, "HH:mm")
                                    color: av.c.muted; font.family: av.t.font; font.pixelSize: Theme.fs(10.5)
                                }
                            }
                            Rectangle {
                                id: dotMark
                                x: 88; anchors.verticalCenter: parent.verticalCenter
                                width: 10; height: 10; radius: Look.square ? 0 : 5
                                color: row.o.myStatus === "NEEDS-ACTION" ? "transparent" : Look.dot(row.o.color)
                                border.width: Look.mono || row.o.myStatus === "NEEDS-ACTION" ? 1.5 : 0
                                border.color: Look.mono ? "#000000" : Look.dot(row.o.color)
                            }
                            Column {
                                anchors.left: dotMark.right; anchors.leftMargin: 12
                                anchors.right: faces.left; anchors.rightMargin: 10
                                anchors.verticalCenter: parent.verticalCenter
                                Text {
                                    width: parent.width; elide: Text.ElideRight
                                    text: row.o.summary + (row.o.turns ? qsTr(" · turns %1").arg(row.o.turns) : "")
                                    color: av.c.text; font.family: av.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                                }
                                Text {
                                    width: parent.width; elide: Text.ElideRight
                                    text: row.o.location || (row.o.kind === "birthday" ? qsTr("from Contacts") : row.o.kind === "holiday" ? row.o.calendarName
                                          : row.o.organizer && row.o.myStatus ? qsTr("Invitation from %1").arg(row.o.organizer) : row.o.calendarName)
                                    color: av.c.muted; font.family: av.t.font; font.pixelSize: Theme.fs(11)
                                }
                            }
                            Row {
                                id: faces
                                anchors.right: chip.left; anchors.rightMargin: chip.visible ? 10 : 0
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: -5
                                Repeater {
                                    model: (row.o.who || []).slice(0, 3)
                                    delegate: Face {
                                        required property var modelData
                                        name: modelData.name || modelData.email
                                        key: modelData.email
                                        photo: modelData.hasPhoto ? modelData.card : ""
                                        size: 24
                                        ring: Look.mono ? "#FFFFFF" : (Look.dark ? "#1E1E21" : "#FFFFFF")
                                    }
                                }
                            }
                            Rectangle {
                                id: chip
                                readonly property string label: row.onNow ? qsTr("Now") : row.isNext ? qsTr("In %1 min").arg(Math.max(1, Math.round((row.o.start - av.now) / 60)))
                                                              : row.o.myStatus === "NEEDS-ACTION" ? qsTr("Not answered") : ""
                                readonly property var tn: row.o.myStatus === "NEEDS-ACTION" && !row.isNext ? Look.tone("warn") : Look.tone("info")
                                visible: label !== "" && (!row.isNext || row.o.start - av.now < 4 * 3600)
                                anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                                width: chipText.implicitWidth + 16; height: 20; radius: Look.pillR
                                color: tn.soft; border.width: 1; border.color: tn.line
                                Text { id: chipText; anchors.centerIn: parent; text: chip.label; color: chip.tn.ink; font.family: av.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold }
                            }
                            MouseArea {
                                id: rowArea
                                anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: { const p = row.mapToItem(null, 0, 0); av.openEvent(row.o, Qt.rect(p.x, p.y, row.width, row.height)) }
                            }
                            Accessible.role: Accessible.Button
                            Accessible.name: o.summary
                        }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: flick.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 4; width: 10 }

    // ---- beside it ----
    Column {
        id: side
        anchors.right: parent.right; anchors.rightMargin: 14
        y: 14
        width: 262
        spacing: 12

        // What's next
        Rectangle {
            id: nextCard
            visible: av.next !== null
            readonly property var o: av.next || ({})
            readonly property var dp: Look.deep(o.color || "#7C3AED")
            width: parent.width; height: nextCol.implicitHeight + 28
            radius: Look.heroR
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: nextCard.dp.a }
                GradientStop { position: 1; color: nextCard.dp.b }
            }
            border.width: Look.mono || Look.classic ? 1 : 0
            border.color: nextCard.dp.border
            Column {
                id: nextCol
                x: 16; y: 14
                width: parent.width - 32
                spacing: 6
                Text {
                    readonly property int mins: Math.round(((nextCard.o.start || 0) - av.now) / 60)
                    text: (nextCard.o.start <= av.now ? qsTr("ON NOW") : mins < 60 ? qsTr("NEXT UP · IN %1 MINUTES").arg(Math.max(1, mins))
                          : mins < 24 * 60 ? qsTr("NEXT UP · AT %1").arg(Cal.format(nextCard.o.start, "HH:mm")) : qsTr("NEXT UP · %1").arg(Cal.format(nextCard.o.start, "ddd d MMM").toUpperCase()))
                    color: nextCard.dp.muted; font.family: av.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.8
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                    text: nextCard.o.summary || ""
                    color: nextCard.dp.text; font.family: av.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: nextCard.o.start ? Cal.format(nextCard.o.start, "HH:mm") + " – " + Cal.format(nextCard.o.end, "HH:mm") + (nextCard.o.location ? " · " + nextCard.o.location : "") : ""
                    color: nextCard.dp.muted; font.family: av.t.font; font.pixelSize: Theme.fs(12)
                }
                Row {
                    visible: (nextCard.o.who || []).length > 0
                    spacing: 6
                    Repeater {
                        model: (nextCard.o.who || []).slice(0, 4)
                        delegate: Face {
                            required property var modelData
                            name: modelData.name || modelData.email; key: modelData.email
                            photo: modelData.hasPhoto ? modelData.card : ""
                            size: 24; ring: Qt.rgba(1, 1, 1, 0.7)
                        }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        readonly property int going: (nextCard.o.who || []).filter(p => p.status === "ACCEPTED").length
                        text: going ? qsTr("%1 going").arg(going) : qsTr("%1 invited").arg(nextCard.o.people || 0)
                        color: nextCard.dp.muted; font.family: av.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
                Row {
                    topPadding: 4
                    spacing: 6
                    Rectangle {
                        visible: (nextCard.o.link || "") !== ""
                        width: joinRow.implicitWidth + 22; height: 30; radius: Look.square ? 0 : 7
                        color: Look.mono ? "#FFFFFF" : "#FFFFFF"
                        Row {
                            id: joinRow
                            anchors.centerIn: parent; spacing: 6
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.2; path: Look.icons.video; color: Look.mono ? "#000000" : Look.hue(nextCard.o.color || "#7C3AED").deep }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Join call"); color: Look.mono ? "#000000" : Look.hue(nextCard.o.color || "#7C3AED").deep; font.family: av.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: av.join(nextCard.o.link) }
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Join call")
                    }
                    Rectangle {
                        width: openText.implicitWidth + 22; height: 30; radius: Look.square ? 0 : 7
                        color: Look.mono ? "#000000" : Qt.rgba(1, 1, 1, 0.16)
                        border.width: 1; border.color: Look.mono ? "#FFFFFF" : Qt.rgba(1, 1, 1, 0.35)
                        Text { id: openText; anchors.centerIn: parent; text: qsTr("Open"); color: "#FFFFFF"; font.family: av.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { const p = nextCard.mapToItem(null, 0, 0); av.openEvent(nextCard.o, Qt.rect(p.x - 380, p.y, 10, 10)) } }
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Open")
                    }
                }
            }
        }

        // This week, in hours
        Rectangle {
            width: parent.width; height: weekCol.implicitHeight + 24
            radius: Look.ir
            color: Look.card
            border.width: 1; border.color: Look.cardBorder
            Column {
                id: weekCol
                x: 14; y: 12
                width: parent.width - 28
                spacing: 8
                Item {
                    width: parent.width; height: 16
                    Text { text: qsTr("This week"); color: av.c.text; font.family: av.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { anchors.right: parent.right; text: qsTr("hours in events"); color: av.c.muted; font.family: av.t.font; font.pixelSize: Theme.fs(11) }
                }
                Row {
                    id: barsRow
                    width: parent.width; height: 80
                    spacing: 8
                    readonly property real most: Math.max(1, av.bars.reduce((m, b) => Math.max(m, b.v), 0))
                    Repeater {
                        model: av.bars
                        delegate: Item {
                            required property var modelData
                            width: (barsRow.width - 6 * 8) / 7; height: barsRow.height
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: bar.top; anchors.bottomMargin: 3
                                text: modelData.v ? Say.digits(String(modelData.v)) : ""
                                color: av.c.muted; font.family: av.t.font; font.pixelSize: Theme.fs(9.5)
                            }
                            Rectangle {
                                id: bar
                                width: parent.width; anchors.bottom: dayLetter.top; anchors.bottomMargin: 4
                                height: Math.max(3, (parent.height - 34) * modelData.v / barsRow.most)
                                radius: Look.square ? 0 : 3
                                color: modelData.today ? (Look.mono ? "#000000" : Look.accentFill) : (Look.mono ? "#FFFFFF" : Look.rgba(av.t.accent, Look.dark ? 0.3 : 0.22))
                                border.width: Look.mono ? 1 : 0; border.color: "#000000"
                            }
                            Text {
                                id: dayLetter
                                anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom
                                // (Urdu and Pashto have no one-letter days: their names shrink to fit)
                                width: parent.width + 4; horizontalAlignment: Text.AlignHCenter
                                fontSizeMode: Text.HorizontalFit; minimumPixelSize: 7
                                text: modelData.d
                                color: modelData.today ? Look.accent : av.c.muted
                                font.family: av.t.font; font.pixelSize: Theme.fs(10); font.weight: modelData.today ? Font.Bold : Font.Normal
                            }
                        }
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: av.freeWords
                    color: av.c.muted; font.family: av.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.15
                }
            }
        }

        // Invitations waiting
        Rectangle {
            visible: av.waiting.length > 0
            readonly property var tn: Look.tone("warn")
            width: parent.width; height: waitRow.implicitHeight + 24
            radius: Look.ir
            color: Look.mono ? "#FFFFFF" : Look.hue("#F59E0B").wash
            border.width: 1; border.color: Look.mono ? "#000000" : Look.hue("#F59E0B").line
            Row {
                id: waitRow
                x: 14; y: 12
                width: parent.width - 28
                spacing: 10
                Item {
                    width: 30; height: 30
                    FxIcon { id: mailIcon; iconId: "mail"; size: 30 }
                    PathIcon { visible: !mailIcon.available; anchors.centerIn: parent; size: 22; path: Look.icons.mail; color: Look.tone("warn").ink }
                }
                Column {
                    width: parent.width - 40
                    spacing: 2
                    Text {
                        text: av.waiting.length === 1 ? qsTr("1 invitation to answer") : qsTr("%1 invitations to answer").arg(av.waiting.length)
                        color: av.c.text; font.family: av.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        readonly property var w: av.waiting[0] || ({})
                        text: w.summary ? qsTr("%1, %2, from %3. Answer in Mail or here.").arg(w.summary).arg(Cal.format(w.start, "ddd d MMM")).arg(w.organizer || qsTr("the organizer")) : ""
                        color: av.c.muted; font.family: av.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.15
                    }
                }
            }
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { const p = parent.mapToItem(null, 0, 0); av.openEvent(av.waiting[0], Qt.rect(p.x - 380, p.y, 10, 10)) } }
        }
    }
}
