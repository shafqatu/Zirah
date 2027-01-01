import QtQuick
import Zirah.Ui
import Zirah.Clocks
import "Sun.js" as Sun

// World clocks (board "World clocks"): cities on a map with tonight's night
// side, a card each with day or night on its face, and Find a time for a
// call. Cities come from the offline places list shared with Zirah Weather;
// time zones from tzdata. Those marked show in the top bar's clock panel
// (three at most).
Item {
    id: page
    signal addCity()
    readonly property var t: Theme.t
    readonly property var world: Clocks.state.world || []
    readonly property double now: Look.now
    readonly property var here: ClocksApp.here
    readonly property var hereZone: ClocksApp.zoneAt(ClocksApp.zone, now)
    readonly property int inPanel: world.filter(p => p.panel !== false).length
    property int pickHour: 14

    function relWords(z) {
        const h = z.rel / 3600
        const hs = h === 0 ? "" : (h > 0 ? "+" : "−") + (Number.isInteger(Math.abs(h)) ? Math.abs(h) : Math.abs(h).toFixed(1)) + " h"
        const day = z.dayDiff === 0 ? qsTr("Today") : z.dayDiff === 1 ? qsTr("Tomorrow") : qsTr("Yesterday")
        return hs ? day + ", " + hs : day
    }
    // (World › Make an Event in Calendar too)
    function makeEvent() { ClocksApp.openCalendar(finder.dayMs + pickHour * 3600000) }
    function setWorld(list) { Clocks.send("setWorld", { places: list }) }
    function remove(i) { const l = world.slice(); l.splice(i, 1); setWorld(l) }
    function togglePanel(i) {
        const l = world.map(p => Object.assign({}, p))
        const on = l[i].panel !== false
        if (!on && inPanel >= 3) return
        l[i].panel = !on
        setWorld(l)
    }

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

            Item {
                width: parent.width; height: Math.max(46, headWords.implicitHeight)
                Column {
                    id: headWords
                    Text { text: qsTr("World clocks"); color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold }
                    Text {
                        text: qsTr("Your time: %1, %2 on %3").arg(page.here.name || ClocksApp.zone).arg(Look.hm(page.now)).arg(Look.dayNames[new Date(page.now).getDay()])
                              + " · " + Look.plural(page.inPanel, qsTr("1 city shown in the top bar’s panel"), qsTr("%1 cities shown in the top bar’s panel"))
                        color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
                IconBtn { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; primary: true; icon: "plus"; text: qsTr("Add a city"); command: "addCity"; keyTip: true; onClicked: page.addCity() }
            }

            WorldMap {
                width: parent.width
                height: Math.round(width * 175 / 450 * 0.78)
                now: page.now
                pins: {
                    const out = []
                    if (page.here.lat !== undefined) out.push({ name: page.here.name, lat: page.here.lat, lon: page.here.lon, label: Look.hm(page.now), home: true })
                    for (let i = 0; i < page.world.length; i++) {
                        const p = page.world[i]
                        if (p.lat === undefined) continue
                        const z = ClocksApp.zoneAt(p.tz, page.now)
                        out.push({ name: p.name, lat: p.lat, lon: p.lon, label: z.hm + (z.dayDiff !== 0 ? " " + Look.dayShort[z.weekday % 7] : ""), home: false,
                                   up: out.some(o => Math.abs(o.lat - p.lat) < 6 && Math.abs(o.lon - p.lon) < 25) })
                    }
                    return out
                }
            }

            // ---- a card each
            Flow {
                id: cards
                width: parent.width
                spacing: 10
                readonly property real cardW: (width - 4 * spacing) / 5
                Repeater {
                    model: [{ here: true }].concat(page.world)
                    delegate: Rectangle {
                        id: card
                        required property var modelData
                        required property int index
                        readonly property bool isHere: modelData.here === true
                        readonly property var place: isHere ? page.here : modelData
                        readonly property var zn: isHere ? page.hereZone : ClocksApp.zoneAt(modelData.tz, page.now)
                        readonly property bool day: place.lat !== undefined ? Sun.isDay(page.now, place.lat, place.lon) : (z.hour >= 7 && z.hour < 19)
                        readonly property var sun: place.lat !== undefined ? Sun.times(page.now, place.lat, place.lon) : ({})
                        // (the sun line above the two buttons: "7:14 am – 5:50 pm" with the
                        // 12-hour clock is too long to stand beside them)
                        width: cards.cardW; height: 128
                        radius: Look.cardR
                        color: isHere ? Look.accentSoft : Look.card
                        border.width: isHere && Look.mono ? 2 : 1
                        border.color: isHere && !Look.mono ? Look.rgba(Look.accentFill, 0.5) : Look.cardBorder
                        Row {
                            x: 12; y: 12; spacing: 9
                            ClockFace { size: 32; hour: card.zn.hour; minute: card.zn.minute; day: card.day; anchors.verticalCenter: parent.verticalCenter }
                            Column {
                                anchors.verticalCenter: parent.verticalCenter
                                // (inside the card: a longer time, Arabic's "١١:٣٥ ص", gets smaller figures)
                                Text { width: Math.min(implicitWidth, card.width - 24 - 32 - 9); fontSizeMode: Text.HorizontalFit; minimumPixelSize: Math.round(Theme.fs(13))
                                       text: card.zn.hm; color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold; font.features: { "tnum": 1 } }
                                Text { width: Math.min(implicitWidth, card.width - 24 - 32 - 9); elide: Text.ElideRight
                                       text: card.isHere ? Look.dayNames[new Date(page.now).getDay()] : page.relWords(card.zn); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                            }
                        }
                        Text {
                            x: 12; y: 62; width: parent.width - 24; elide: Text.ElideRight
                            text: card.isHere ? qsTr("%1 · here").arg(page.here.name || "") : card.modelData.name
                            color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                        }
                        Row {
                            x: 12; y: 84; spacing: 5
                            visible: card.sun.rise !== undefined
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons[card.day ? "sun" : "moon"]; size: 11; lineWidth: 2; color: Theme.c.muted }
                            Text {
                                width: Math.min(implicitWidth, card.width - 24 - 16); elide: Text.ElideRight
                                text: card.sun.rise ? ClocksApp.zoneAt(card.place.tz || ClocksApp.zone, card.sun.rise).hm + " – " + ClocksApp.zoneAt(card.place.tz || ClocksApp.zone, card.sun.set).hm : ""
                                color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                            }
                        }
                        // Shown in the clock panel; remove
                        Row {
                            visible: !card.isHere
                            anchors.right: parent.right; anchors.rightMargin: 6; anchors.bottom: parent.bottom; anchors.bottomMargin: 6
                            spacing: 2
                            Rectangle {
                                id: pinButton
                                width: 22; height: 22; radius: Look.square ? 0 : 5
                                readonly property bool on: card.modelData.panel !== false
                                color: on ? Look.accentSoft : (pinMouse.containsMouse ? Theme.c.hover : "transparent")
                                PathIcon { anchors.centerIn: parent; path: Look.icons.panel; size: 12; lineWidth: 2; color: parent.on ? Look.accent : Theme.c.muted }
                                MouseArea { id: pinMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.togglePanel(card.index - 1) }
                                Accessible.role: Accessible.CheckBox
                                Accessible.name: qsTr("Show in the clock panel")
                                Accessible.checked: on
                                HoverTip { target: pinButton; hovered: pinMouse.containsMouse; text: pinButton.on ? qsTr("Hide from the clock panel") : qsTr("Show in the clock panel") }
                            }
                            Rectangle {
                                id: removeButton
                                width: 22; height: 22; radius: Look.square ? 0 : 5
                                color: xMouse.containsMouse ? Theme.c.hover : "transparent"
                                PathIcon { anchors.centerIn: parent; path: Look.icons.x; size: 11; lineWidth: 2; color: Theme.c.muted }
                                MouseArea { id: xMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.remove(card.index - 1) }
                                Accessible.role: Accessible.Button
                                Accessible.name: qsTr("Remove %1").arg(card.modelData.name)
                                HoverTip { target: removeButton; hovered: xMouse.containsMouse; text: qsTr("Remove") }
                            }
                        }
                    }
                }
            }

            // ---- find a time
            Rectangle {
                id: finder
                width: parent.width
                visible: page.world.length > 0
                readonly property var rows: [{ name: page.here.name || qsTr("Here"), tz: ClocksApp.zone }].concat(page.world.filter(p => p.panel !== false).slice(0, 3))
                height: 64 + rows.length * 28
                radius: Look.cardR; color: Look.card; border.width: 1; border.color: Look.cardBorder
                readonly property double dayMs: Look.dayStart(page.now)
                readonly property var hours: rows.map(r => ClocksApp.hoursIn(r.tz, finder.dayMs))
                Text {
                    id: findTitle
                    x: 16; y: 12
                    text: qsTr("Find a time") + " · " + Look.dayNames[new Date(page.now).getDay()]
                    color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Row {
                    anchors.right: parent.right; anchors.rightMargin: 16; y: 13
                    spacing: 12
                    // (the times in each city cut short before the title at the left; the tip has them whole)
                    Text {
                        id: pickWords
                        width: Math.max(0, Math.min(implicitWidth, finder.width - 16 - findTitle.width - 16 - 12 - makeEvent.width - 16))
                        elide: Text.ElideRight
                        HoverHandler { id: pickHover }
                        HoverTip { target: pickWords; hovered: pickHover.hovered && pickWords.truncated; text: pickWords.text }
                        text: {
                            const parts = []
                            // (a city just added has its row a moment before its hours)
                            for (let i = 1; i < finder.rows.length; i++) {
                                const h = (finder.hours[i] || [])[page.pickHour]
                                if (h) parts.push(Look.hmOf(h.hour, h.minute) + qsTr(" in ") + finder.rows[i].name)
                            }
                            return qsTr("%1 in %2 is %3").arg(Look.hmOf(page.pickHour, 0)).arg(finder.rows[0].name).arg(parts.join(qsTr(" and ")))
                        }
                        color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                    }
                    Text {
                        id: makeEvent
                        text: qsTr("Make an event in Calendar")
                        color: Look.accent; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                        MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: page.makeEvent() }
                    }
                }
                Item {
                    id: grid
                    x: 16; y: 40
                    width: parent.width - 32; height: finder.rows.length * 28
                    readonly property real cellW: (width - 84) / 24
                    Repeater {
                        model: finder.rows
                        delegate: Item {
                            id: frow
                            required property var modelData
                            required property int index
                            y: index * 28; width: grid.width; height: 26
                            Text { width: 80; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; text: frow.modelData.name; color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                            Repeater {
                                model: finder.hours[frow.index] || []
                                delegate: Rectangle {
                                    required property var modelData
                                    required property int index
                                    readonly property bool work: modelData.hour >= 8 && modelData.hour < 17
                                    readonly property bool night: modelData.hour >= 22 || modelData.hour < 6
                                    x: 84 + index * grid.cellW; width: grid.cellW - 2; height: 24
                                    radius: Look.square ? 0 : 3
                                    color: work ? Look.tone("ok").soft : night ? Look.night : Look.track
                                    border.width: Look.mono && !night ? 1 : 0; border.color: Look.ink
                                    Text {
                                        anchors.centerIn: parent
                                        text: Look.two(modelData.hour) + (modelData.minute ? "½" : "")
                                        color: night && Look.mono ? "#FFFFFF" : parent.work ? Look.tone("ok").ink : Theme.c.muted
                                        font.family: page.t.font; font.pixelSize: Theme.fs(10)
                                    }
                                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.pickHour = index }
                                }
                            }
                        }
                    }
                    Rectangle {
                        x: 84 + page.pickHour * grid.cellW - 2; y: -3
                        width: grid.cellW + 2; height: grid.height + 4
                        radius: Look.square ? 0 : 4
                        color: "transparent"; border.width: 2; border.color: Look.mono ? Look.ink : Look.accentFill
                    }
                }
            }

            Text {
                visible: page.world.length === 0
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Add the cities of the people you talk to. Each gets a card here, and up to three show in the top bar’s clock panel.")
                color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 4; width: 10 }
}
