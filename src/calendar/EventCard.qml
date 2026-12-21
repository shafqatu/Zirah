import QtQuick
import Zirah.Ui
import Zirah.Pim
import Zirah.Calendar

// An event's card, beside it: when (in both zones when it was set in
// another, with a strip of the hours and a warning when the clocks change on
// different days), who made it, who's going, where, the repeat in words,
// reminders, and Join, Edit and Delete.
Item {
    id: card
    property var o: null                   // the occurrence clicked
    property var d: ({})                   // its details from the service
    property rect at: Qt.rect(0, 0, 0, 0)
    property bool loading: false
    signal command(string id)              // deleteEvent, openInContacts, editEvent, joinCall (Main.qml's run)
    signal closed()
    property var commands: null            // the window's CommandList (the icons' tips)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    visible: false
    anchors.fill: parent

    function show(occ, rect) {
        o = occ
        at = rect
        d = ({})
        visible = true
        forceActiveFocus()
        if (occ.kind === "event") {
            loading = true
            Pim.ask("event", { calendar: occ.calendar, uid: occ.uid, recurrenceId: occ.recurrenceId || 0 }, function (r) {
                card.loading = false
                if (card.o && card.o.key === occ.key) card.d = r.event || ({ error: r.error })
            })
        }
    }
    function hide() { if (!visible) return; visible = false; closed() }
    Keys.onEscapePressed: hide()

    readonly property bool isEvent: o && o.kind === "event"
    readonly property string zone: d.tz && d.tz !== "UTC" && d.tz !== Cal.localZone ? d.tz : ""
    readonly property bool otherZone: zone !== "" && o && Cal.offsetAt(zone, o.start) !== Cal.localOffsetAt(o.start)
    readonly property var change: {
        if (!otherZone || !d.recurring || !o) return null
        const now = Cal.demoNow || Date.now() / 1000
        const a = Cal.nextChange(zone, now), b = Cal.nextChange(Cal.localZone, now)
        if (!a.at || !b.at) return null
        const days = Math.round(Math.abs(a.at - b.at) / 86400)
        if (days < 1) return null
        const theirsFirst = a.at < b.at
        const first = theirsFirst ? a : b
        const shift = theirsFirst ? -(a.after - a.before) : (b.after - b.before)
        return { who: Cal.cityOf(theirsFirst ? zone : Cal.localZone), other: Cal.cityOf(theirsFirst ? Cal.localZone : zone), at: first.at, days: days,
                 until: theirsFirst ? b.at : a.at, here: o.start + shift, first: theirsFirst }
    }
    function timeRange(s, e, zone) { return Cal.format(s, "HH:mm", zone) + " – " + Cal.format(e, "HH:mm", zone) }
    function alarmWords(list) {
        if (!list || !list.length) return ""
        return list.map(m => m === 0 ? qsTr("at the start") : m % 1440 === 0 ? (m === 1440 ? qsTr("1 day before") : qsTr("%1 days before").arg(m / 1440))
                                   : m % 60 === 0 ? (m === 60 ? qsTr("1 hour before") : qsTr("%1 hours before").arg(m / 60)) : qsTr("%1 min before").arg(m)).join(", ")
    }
    readonly property string statusWords: {
        const st = d.attendees ? (d.attendees.find(p => d.myEmail && p.email.toLowerCase() === d.myEmail.toLowerCase()) || {}).status : ""
        return st === "ACCEPTED" ? qsTr("you said Yes") : st === "DECLINED" ? qsTr("you said No") : st === "TENTATIVE" ? qsTr("you said Maybe")
             : st === "NEEDS-ACTION" ? qsTr("you haven’t answered") : ""
    }

    MouseArea { anchors.fill: parent; onClicked: card.hide(); onWheel: (w) => { w.accepted = false; card.hide() } }

    Rectangle {
        id: box
        width: 380
        height: col.implicitHeight + 32
        readonly property real wantX: card.at.x + card.at.width + 10 + width < card.width - 10 ? card.at.x + card.at.width + 10 : card.at.x - width - 10
        x: Math.max(10, Math.min(card.width - width - 10, wantX))
        y: Math.max(50, Math.min(card.height - height - 14, card.at.y - 20))
        radius: Look.square ? 0 : 12
        color: Look.sheetBg
        border.width: 1; border.color: Look.sheetBorder
        MouseArea { anchors.fill: parent }
        Rectangle {
            z: -1
            anchors.fill: parent
            anchors.topMargin: Look.mono || Look.classic ? 4 : 10; anchors.leftMargin: Look.mono || Look.classic ? 4 : -4
            anchors.rightMargin: Look.mono || Look.classic ? -4 : -4; anchors.bottomMargin: Look.mono || Look.classic ? -4 : -16
            radius: parent.radius + 4
            color: Look.mono ? "#000000" : (Look.classic ? Qt.rgba(0, 0, 0, 0.35) : Qt.rgba(0, 0, 0, Look.dark ? 0.35 : 0.12))
        }
        Column {
            id: col
            x: 18; y: 16
            width: parent.width - 36
            spacing: 10

            Item {
                width: parent.width; height: Math.max(22, titleText.implicitHeight)
                Rectangle {
                    id: calDot
                    y: 5; width: 12; height: 12; radius: Look.square ? 0 : 3
                    color: card.o ? Look.dot(card.o.color) : "transparent"
                }
                Text {
                    id: titleText
                    anchors.left: calDot.right; anchors.leftMargin: 8; anchors.right: where.left; anchors.rightMargin: 8
                    wrapMode: Text.Wrap
                    text: card.o ? (card.o.summary || qsTr("(no title)")) : ""
                    color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                }
                Text {
                    id: where
                    anchors.right: parent.right; y: 4
                    width: Math.min(implicitWidth, 150); elide: Text.ElideRight
                    text: card.o ? card.o.calendarName + (card.d.accountWords && card.d.accountKind !== "local" ? " · " + String(card.d.accountWords).split(" · ").pop() : "") : ""
                    color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11)
                }
            }
            Column {
                width: parent.width
                spacing: 1
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: !card.o ? "" : card.o.allDay
                          ? (card.o.endDate && card.o.endDate !== card.o.startDate && (card.o.end - card.o.start) > 90000
                             ? Cal.format(card.o.start, "dddd d MMMM") + " – " + Cal.format(card.o.end - 43200, "dddd d MMMM") : Cal.format(card.o.start, "dddd d MMMM") + qsTr(", all day"))
                          : Cal.format(card.o.start, "dddd d MMMM") + ", " + card.timeRange(card.o.start, card.o.end) + (card.otherZone ? qsTr(" here") : "")
                    color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Text {
                    visible: text !== ""
                    width: parent.width; wrapMode: Text.Wrap
                    text: {
                        if (!card.o) return ""
                        const parts = []
                        if (card.otherZone) parts.push(qsTr("%1 in %2").arg(card.timeRange(card.o.start, card.o.end, card.zone)).arg(Cal.cityOf(card.zone))
                                                       + (card.d.organizer && card.d.organizer.name ? qsTr(", where %1 set it").arg(card.d.organizer.name) : ""))
                        if (card.d.repeat && card.d.repeat.words) parts.push(card.d.repeat.words.charAt(0).toLowerCase() + card.d.repeat.words.slice(1))
                        if (card.o.kind === "holiday") parts.push(card.o.expected ? qsTr("expected: by the moon, it may be a day either side") : card.o.substitute ? qsTr("a weekday off in place of the weekend") : card.o.calendarName)
                        if (card.o.kind === "birthday") parts.push(card.o.turns ? qsTr("turns %1 · from Contacts").arg(card.o.turns) : qsTr("from Contacts"))
                        return parts.join(" · ")
                    }
                    color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            // The hours in both zones
            Rectangle {
                visible: card.otherZone
                width: parent.width; height: zcol.implicitHeight + 16
                radius: Look.ir
                color: Look.card; border.width: 1; border.color: Look.cardBorder
                Column {
                    id: zcol
                    x: 8; y: 8
                    spacing: 3
                    Repeater {
                        model: card.otherZone ? [{ name: Cal.localZoneName, zone: "" }, { name: Cal.cityOf(card.zone), zone: card.zone }] : []
                        delegate: Row {
                            id: zrow
                            required property var modelData
                            required property int index
                            spacing: 3
                            Text {
                                width: 62; anchors.verticalCenter: parent.verticalCenter
                                elide: Text.ElideRight
                                text: zrow.modelData.name
                                color: zrow.index === 1 ? (Look.mono ? "#000000" : Look.hue("#0891B2").ink) : card.c.text
                                font.family: card.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
                            }
                            Repeater {
                                model: 8
                                delegate: Rectangle {
                                    required property int index
                                    readonly property double s: Math.floor(card.o.start / 3600) * 3600 + (index - 3) * 3600
                                    readonly property int hr: parseInt(Cal.format(s, "H", zrow.modelData.zone))
                                    readonly property bool at: index === 3
                                    readonly property bool night: hr < 7 || hr >= 21
                                    width: 31; height: 22; radius: Look.boxR
                                    color: at ? (Look.mono ? "#000000" : Look.accentFill) : night ? (Look.mono ? "#FFFFFF" : (Look.dark ? Qt.rgba(0, 0, 0, 0.3) : Look.rgba("#0F172A", 0.08))) : "transparent"
                                    border.width: Look.mono && !at ? (night ? 0 : 1) : 0; border.color: "#000000"
                                    Text {
                                        anchors.centerIn: parent
                                        text: Cal.format(parent.s, "HH", zrow.modelData.zone)
                                        color: parent.at ? (Look.mono ? "#FFFFFF" : card.t.onAccent) : card.c.text
                                        font.family: card.t.font; font.pixelSize: Theme.fs(10.5); font.weight: parent.at ? Font.Bold : Font.Normal
                                    }
                                }
                            }
                        }
                    }
                    Text {
                        leftPadding: 65
                        text: qsTr("Night hours are shaded. Both rows are the same moments.")
                        color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(10.5)
                    }
                }
            }
            // The clocks change on different days
            Rectangle {
                visible: card.change !== null
                width: parent.width; height: changeText.implicitHeight + 18
                radius: Look.ir
                readonly property var tn: Look.tone("warn")
                color: tn.soft; border.width: 1; border.color: tn.line
                PathIcon { x: 10; y: 10; size: 15; lineWidth: 2.2; path: Look.icons.clock; color: parent.tn.ink }
                Text {
                    id: changeText
                    x: 34; y: 9; width: parent.width - 44
                    wrapMode: Text.Wrap
                    textFormat: Text.StyledText
                    text: card.change ? qsTr("%1 moves its clocks on %2, %3 before %4. Until %5 this is at <b>%6</b> here.")
                                         .arg(card.change.who).arg(Cal.format(card.change.at, "d MMMM")).arg(card.change.days >= 14 && card.change.days % 7 === 0 ? qsTr("%1 weeks").arg(card.change.days / 7) : qsTr("%1 days").arg(card.change.days))
                                         .arg(card.change.other).arg(Cal.format(card.change.until, "d MMMM")).arg(Cal.format(card.change.here, "HH:mm")) : ""
                    color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.15
                }
            }
            // Facts
            Rectangle {
                readonly property var rows: {
                    const out = []
                    const dd = card.d
                    if (!card.isEvent) return out
                    if (dd.organizer && dd.organizer.email) out.push({ label: qsTr("Made by"), value: (dd.organizer.name ? dd.organizer.name + " · " : "") + dd.organizer.email })
                    if (dd.attendees && dd.attendees.length) out.push({ label: qsTr("People"), value: qsTr("%1 invited").arg(dd.attendees.length) + (card.statusWords ? " · " + card.statusWords : ""), faces: dd.attendees })
                    if (dd.link) out.push({ label: qsTr("Join"), value: dd.link.replace(/^https?:\/\//, ""), hint: qsTr("Opens in Firefox after asking you") })
                    if (dd.location && dd.location !== dd.link) out.push({ label: qsTr("Where"), value: dd.location })
                    if (dd.alarms && dd.alarms.length) out.push({ label: qsTr("Remind"), value: card.alarmWords(dd.alarms) })
                    if (dd.description) out.push({ label: qsTr("Notes"), value: dd.description.length > 220 ? dd.description.slice(0, 220) + "…" : dd.description })
                    return out
                }
                visible: rows.length > 0
                width: parent.width; height: factCol.implicitHeight
                radius: Look.ir
                color: "transparent"; border.width: 1; border.color: Look.cardBorder
                Column {
                    id: factCol
                    width: parent.width
                    Repeater {
                        model: parent.parent.rows
                        delegate: Item {
                            id: fr
                            required property var modelData
                            required property int index
                            width: factCol.width; height: Math.max(32, valCol.implicitHeight + 12)
                            Rectangle { visible: fr.index > 0; width: parent.width; height: 1; color: Look.line }
                            Text { x: 10; y: 9; width: 60; text: fr.modelData.label; color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11) }
                            Column {
                                id: valCol
                                x: 76; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 86
                                spacing: 3
                                Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 4; elide: Text.ElideRight; text: fr.modelData.value; color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium }
                                Text { visible: !!fr.modelData.hint; text: fr.modelData.hint || ""; color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(10.5) }
                                Row {
                                    visible: !!fr.modelData.faces
                                    spacing: 4
                                    Repeater {
                                        model: (fr.modelData.faces || []).slice(0, 8)
                                        delegate: Face {
                                            required property var modelData
                                            name: modelData.name || modelData.email; key: modelData.email
                                            photo: modelData.hasPhoto ? (modelData.card || "") : ""
                                            status: modelData.status || ""
                                            size: 22
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
            Text {
                visible: card.loading || !!card.d.error
                text: card.d.error || qsTr("Reading the event…")
                color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                IconBtn {
                    visible: card.isEvent && !card.o.readOnly && !card.loading && !card.d.error
                    icon: "trash"; tip: qsTr("Delete"); width: 30
                    command: "deleteEvent"; commands: card.commands
                    onClicked: card.command(command)
                }
                IconBtn {
                    visible: card.o && card.o.kind === "birthday"
                    text: qsTr("Open in Contacts")
                    command: "openInContacts"
                    onClicked: card.command(command)
                }
                IconBtn {
                    visible: card.isEvent && !card.o.readOnly && !card.loading && !card.d.error
                    text: qsTr("Edit…")
                    command: "editEvent"
                    onClicked: card.command(command)
                }
                IconBtn {
                    visible: !!(card.o && card.o.link)
                    primary: true
                    icon: "video"; text: qsTr("Join call")
                    command: "joinCall"
                    onClicked: card.command(command)
                }
                IconBtn {
                    visible: !(card.o && card.o.link)
                    primary: true
                    text: qsTr("Close")
                    onClicked: card.hide()
                }
            }
        }
    }
}
