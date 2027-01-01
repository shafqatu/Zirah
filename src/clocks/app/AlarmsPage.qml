import QtQuick
import Zirah.Ui
import Zirah.Clocks
import "Sun.js" as Sun

// Alarms (board "Alarms"): the next alarm leads on a deep card with the
// coming 24 hours as a dial; below, each alarm as a card (its time, name,
// days, sound, a switch), then the week ahead with the night shaded.
Item {
    id: page
    signal edit(var alarm)
    signal newAlarm()
    readonly property var t: Theme.t
    readonly property var st: Clocks.state
    readonly property var alarms: st.alarms || []
    readonly property var next: st.next || {}
    readonly property double now: Look.now
    readonly property var here: ClocksApp.here
    readonly property var deep: Look.deepOf(Look.alarmHue)
    readonly property var nextAlarm: {
        for (let i = 0; i < alarms.length; i++) if (alarms[i].id === next.id) return alarms[i]
        return null
    }
    readonly property int onCount: alarms.filter(a => a.on).length

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.implicitHeight + 40
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: col
            x: 22; y: 18
            width: page.width - 44
            spacing: 14

            // ---- the header
            Item {
                width: parent.width; height: Math.max(46, headWords.implicitHeight)
                Column {
                    id: headWords
                    Text { text: qsTr("Alarms"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold }
                    Text {
                        text: (page.alarms.length === 0 ? qsTr("None yet")
                               : Look.plural(page.alarms.length, qsTr("1 alarm"), qsTr("%1 alarms")) + ", " + qsTr("%1 on").arg(page.onCount))
                              + " · " + qsTr("they ring even in Do Not Disturb")
                        color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
                IconBtn { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; primary: true; icon: "plus"; text: qsTr("New alarm"); command: "newAlarm"; keyTip: true; onClicked: page.newAlarm() }
            }

            // ---- the next alarm
            Rectangle {
                id: hero
                width: parent.width; height: Math.max(218, heroWords.implicitHeight + 40)
                radius: Look.heroR
                border.width: Look.mono ? 2 : (page.deep.border === "transparent" ? 0 : 1)
                border.color: page.deep.border
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: page.deep.a }
                    GradientStop { position: 1; color: page.deep.b }
                }
                readonly property double at: page.next.at || 0
                Column {
                    id: heroWords
                    x: 24; y: 20
                    width: parent.width - dial.width - 60
                    spacing: 4
                    Text {
                        text: page.next.snoozed ? qsTr("Snoozed") : qsTr("Next alarm")
                        color: page.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                    Text {
                        text: hero.at ? Look.hm(hero.at) : "––:––"
                        color: page.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(64); font.weight: Font.Bold
                        font.features: { "tnum": 1 }
                        lineHeight: 0.95
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: hero.at ? ((page.next.name ? page.next.name + " · " : "") + Look.dayWords(hero.at, page.now, true)) : qsTr("No alarm is set")
                        color: page.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(15.5); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: {
                            if (!hero.at) return qsTr("New alarm sets one; it rings over Do Not Disturb and on the lock screen.")
                            const a = page.nextAlarm
                            let s = qsTr("Rings in %1").arg(Look.span(hero.at - page.now))
                            if (a && a.days && a.days.length > 0) s += qsTr(", then %1 at %2.").arg(a.daysWords === qsTr("Every day") ? qsTr("every day") : a.daysWords === qsTr("Weekdays") ? qsTr("every weekday") : a.daysWords === qsTr("Weekends") ? qsTr("every weekend day") : qsTr("on %1").arg(a.daysWords)).arg(Look.hmOf(a.hour, a.minute))
                            else s += "."
                            return s
                        }
                        color: page.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    Item { width: 1; height: 8 }
                    Row {
                        spacing: 8
                        visible: hero.at > 0
                        Repeater {
                            model: [
                                { icon: "laptop", text: page.next.wake === false ? qsTr("Doesn’t wake the computer") : qsTr("Wakes the computer") },
                                { icon: "bellOff", text: qsTr("Rings in Do Not Disturb") }
                            ]
                            delegate: Rectangle {
                                required property var modelData
                                width: chipRow.implicitWidth + 18; height: 26
                                radius: Look.square ? 0 : 7
                                color: page.deep.chip
                                border.width: 1; border.color: page.deep.chipLine
                                Row {
                                    id: chipRow
                                    anchors.centerIn: parent
                                    spacing: 6
                                    PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons[modelData.icon]; size: 13; lineWidth: 2; color: page.deep.text }
                                    Text { anchors.verticalCenter: parent.verticalCenter; text: modelData.text; color: page.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                                }
                            }
                        }
                    }
                    IconBtn {
                        visible: !hero.at
                        icon: "plus"; text: qsTr("New alarm"); command: "newAlarm"; keyTip: true; onClicked: page.newAlarm()
                    }
                }
                Dial24 {
                    id: dial
                    anchors.right: parent.right; anchors.rightMargin: 26
                    anchors.verticalCenter: parent.verticalCenter
                    deep: page.deep
                    now: page.now
                    place: page.here
                    alarms: {
                        const out = []
                        for (let i = 0; i < page.alarms.length; i++) {
                            const a = page.alarms[i]
                            if (a.on && a.next && a.next - page.now < 86400000) out.push({ at: a.next, main: a.id === page.next.id })
                        }
                        return out
                    }
                }
            }

            // ---- the alarms
            Grid {
                id: grid
                width: parent.width
                columns: 2
                columnSpacing: 14; rowSpacing: 14
                Repeater {
                    model: page.alarms
                    delegate: Rectangle {
                        id: card
                        required property var modelData
                        readonly property bool isNext: modelData.id === page.next.id
                        width: (grid.width - grid.columnSpacing) / 2; height: 100
                        radius: Look.cardR
                        color: hoverCard.containsMouse ? Qt.lighter(Look.card, 1.02) : Look.card
                        border.width: Look.mono ? (isNext ? 2 : 1) : 1
                        border.color: isNext && !Look.mono ? Look.rgba(Look.accentFill, 0.45) : Look.cardBorder
                        MouseArea { id: hoverCard; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.edit(card.modelData) }
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Alarm %1 %2, %3").arg(Look.hmOf(modelData.hour, modelData.minute)).arg(modelData.name || "").arg(modelData.on ? qsTr("on") : qsTr("off"))
                        Item {
                            anchors.fill: parent
                            opacity: card.modelData.on ? 1 : 0.5
                            Row {
                                x: 16; y: 12
                                spacing: 10
                                Text {
                                    id: alarmTime
                                    text: Look.hmOf(card.modelData.hour, card.modelData.minute)
                                    color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(32); font.weight: Font.DemiBold
                                    font.features: { "tnum": 1 }
                                }
                                Column {
                                    anchors.verticalCenter: parent.verticalCenter
                                    // (what the time leaves, clear of the switch: "7:00 am" is wider than "07:00")
                                    width: Math.max(40, card.width - alarmTime.width - 104)
                                    Text { width: parent.width; elide: Text.ElideRight; text: card.modelData.name || qsTr("Alarm"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                                    Text {
                                        width: parent.width; elide: Text.ElideRight
                                        text: {
                                            const a = card.modelData
                                            if (!a.on) return qsTr("Off")
                                            const when = a.next ? Look.dayWords(a.next, page.now, false) : ""
                                            const w = when.charAt(0).toUpperCase() + when.slice(1)
                                            const how = a.days.length === 0 ? qsTr("once") : a.daysWords === qsTr("Every day") ? qsTr("every day") : a.daysWords === qsTr("Weekdays") ? qsTr("weekdays") : a.daysWords
                                            return w + " · " + how + (a.ringMin !== 10 ? qsTr(", rings %1 min").arg(a.ringMin) : "") + (a.skip ? qsTr(" · skips %1").arg(a.skip.slice(5).replace("-", "/")) : "")
                                        }
                                        color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                                    }
                                }
                            }
                            DayDots { id: cardDots; x: 16; anchors.bottom: parent.bottom; anchors.bottomMargin: 14; days: card.modelData.days; dim: !card.modelData.on }
                            // (the sound's name cut short before the days, whole words in Urdu and
                            // Pashto; left out when there's no room for it at all)
                            Row {
                                readonly property real room: cardDots.parent.width - 16 - cardDots.width - 12 - 16 - 17
                                visible: room >= 40
                                anchors.right: parent.right; anchors.rightMargin: 16
                                anchors.bottom: parent.bottom; anchors.bottomMargin: 15
                                spacing: 5
                                PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.sound; size: 12; lineWidth: 2; color: Theme.c.muted }
                                Text { width: Math.max(0, Math.min(implicitWidth, parent.room)); elide: Text.ElideRight
                                       text: card.modelData.soundName || ""; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                            }
                        }
                        Toggle {
                            anchors.right: parent.right; anchors.rightMargin: 16
                            y: 16
                            checked: card.modelData.on
                            name: qsTr("Alarm on")
                            onToggled: (on) => Clocks.send("setAlarmOn", { alarmId: card.modelData.id, on: on })
                        }
                    }
                }
            }

            // ---- the week ahead
            Rectangle {
                width: parent.width
                height: 172
                visible: page.alarms.length > 0
                radius: Look.cardR
                color: Look.card
                border.width: 1; border.color: Look.cardBorder
                readonly property var sun: page.here && page.here.lat !== undefined ? Sun.times(page.now, page.here.lat, page.here.lon) : ({})
                Text { x: 16; y: 12; text: qsTr("This week"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text {
                    anchors.right: parent.right; anchors.rightMargin: 16; y: 13
                    text: qsTr("Dots ring, rings are off") + (page.here.name ? " · " + qsTr("the shaded part is night in %1").arg(page.here.name) : "")
                    color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                }
                Item {
                    id: chart
                    x: 66; y: 38
                    width: parent.width - 66 - 26; height: 104
                    readonly property real rowH: 14
                    function xOf(h) { return h / 24 * width }
                    // Night: before sunrise and after sunset
                    Rectangle {
                        readonly property real riseH: parent.parent.sun.rise ? new Date(parent.parent.sun.rise).getHours() + new Date(parent.parent.sun.rise).getMinutes() / 60 : 6
                        width: chart.xOf(riseH); height: 7 * chart.rowH; color: Look.night
                    }
                    Rectangle {
                        readonly property real setH: parent.parent.sun.set ? new Date(parent.parent.sun.set).getHours() + new Date(parent.parent.sun.set).getMinutes() / 60 : 18
                        x: chart.xOf(setH); width: chart.width - x; height: 7 * chart.rowH; color: Look.night
                    }
                    Repeater {
                        model: 7
                        delegate: Item {
                            id: dayRow
                            required property int index
                            readonly property double dayMs: Look.dayStart(page.now) + (index + 1) * 86400000 + 3600000
                            readonly property date d: new Date(dayMs)
                            readonly property int iso: (d.getDay() + 6) % 7 + 1
                            readonly property string isoDate: d.getFullYear() + "-" + Look.two(d.getMonth() + 1) + "-" + Look.two(d.getDate())
                            y: index * chart.rowH
                            width: chart.width; height: chart.rowH
                            Rectangle { y: chart.rowH / 2; width: parent.width; height: 1; color: Look.line; opacity: 0.6 }
                            Text {
                                x: -58; anchors.verticalCenter: parent.verticalCenter
                                text: Look.dayShort[dayRow.d.getDay()] + " " + dayRow.d.getDate()
                                color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                            }
                            Repeater {
                                model: page.alarms.filter(a => (a.days.length === 0 ? a.date === dayRow.isoDate : a.days.indexOf(dayRow.iso) >= 0))
                                delegate: Rectangle {
                                    required property var modelData
                                    readonly property bool rings: modelData.on && modelData.skip !== dayRow.isoDate
                                    width: 9; height: 9; radius: Look.square ? 0 : 4.5
                                    x: chart.xOf(modelData.hour + modelData.minute / 60) - 4.5
                                    anchors.verticalCenter: parent.verticalCenter
                                    color: rings ? Look.accentFill : Look.paper
                                    border.width: rings ? (Look.mono ? 0 : 1.5) : 1.5
                                    border.color: rings ? (Look.dark ? "#18181B" : "#FFFFFF") : Theme.c.muted
                                }
                            }
                        }
                    }
                    Repeater {
                        model: [0, 6, 12, 18, 24]
                        delegate: Text {
                            required property var modelData
                            x: chart.xOf(modelData) - width / 2; y: 7 * chart.rowH + 4
                            text: Look.two(modelData) + ":00"
                            color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10)
                        }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 4; width: 10 }
}
