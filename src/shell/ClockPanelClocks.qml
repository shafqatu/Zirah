import QtQuick
import Zirah.Ui
import Zirah.Shell

// Zirah Clocks' part of the clock panel (the board "Clock panel"), between
// Calendar's Today and the notifications: three world clocks, each a small
// face (day or night) with its time, and the next alarm (when one is set
// within the coming day) with how long until it rings. Open Clocks.
Column {
    id: part
    readonly property var t: Theme.t
    readonly property var next: Clocks.nextAlarm
    readonly property bool mono: t.style === "mono"
    // The cities' times and the next alarm's "in 2 h" are worked out when
    // read: again when Clocks' state changes, when the panel opens, and on
    // each turn of the bar's clock while it is open. (A binding that only
    // read Shell.timeText beside them lost that read when Qt compiled it,
    // so the cities stood still at the time their list last changed: the
    // release candidate's check of 0.9.10.)
    readonly property bool shown: Shell.openPanel === "clock"
    property var world: Clocks.panelWorld
    property double now: Date.now()
    function refresh() { world = Clocks.panelWorld; now = Date.now() }
    onShownChanged: if (shown) refresh()
    Connections { target: Clocks; function onChanged() { part.refresh() } }
    Connections { target: Shell; enabled: part.shown; function onClockChanged() { part.refresh() } }
    visible: Clocks.connected && (world.length > 0 || !!next.at)
    spacing: 6

    Rectangle { width: parent.width; height: 1; color: part.t.divider }
    Row {
        width: parent.width
        topPadding: 4
        Text { width: parent.width - openClocks.width; text: qsTr("Clocks"); color: part.t.muted; font.family: part.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Medium }
        Text {
            id: openClocks
            text: qsTr("Open Clocks"); color: part.t.accent; font.family: part.t.font; font.pixelSize: Theme.fs(11)
            MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; Accessible.role: Accessible.Button; Accessible.name: qsTr("Open Clocks"); onClicked: { Shell.closePanels(); Clocks.openClocks("world") } }
        }
    }
    Row {
        visible: part.world.length > 0
        spacing: 6
        Repeater {
            model: part.world
            delegate: Rectangle {
                required property var modelData
                width: (part.width - 12) / 3; height: 40
                radius: part.t.popRadius > 0 ? 8 : 0
                color: part.mono ? "transparent" : Qt.alpha(part.t.text, 0.05)
                border.width: 1; border.color: part.t.divider
                Accessible.role: Accessible.StaticText
                Accessible.name: modelData.name + " " + modelData.hm
                // A small face, white by day and dark at night
                Rectangle {
                    id: face
                    x: 7; anchors.verticalCenter: parent.verticalCenter
                    width: 24; height: 24; radius: part.t.popRadius > 0 ? 12 : 2
                    readonly property bool day: modelData.day === true
                    readonly property color hand: part.mono ? (day ? "#000000" : "#FFFFFF") : (day ? "#0F172A" : "#FFFFFF")
                    color: part.mono ? (day ? "#FFFFFF" : "#000000") : (day ? "#FFFFFF" : "#1E1B4B")
                    border.width: 1; border.color: part.mono ? "#000000" : Qt.alpha(part.t.text, 0.2)
                    Rectangle {
                        id: hh
                        width: 2; height: 7; radius: 1; color: face.hand
                        x: 11; y: 12 - height
                        transform: Rotation { origin.x: 1; origin.y: hh.height; angle: (modelData.hour % 12 + modelData.minute / 60) * 30 }
                    }
                    Rectangle {
                        id: mh
                        width: 1.5; height: 10; radius: 0.75
                        color: part.mono ? face.hand : (face.day ? part.t.accent : "#FBBF24")
                        x: 11.25; y: 12 - height
                        transform: Rotation { origin.x: 0.75; origin.y: mh.height; angle: modelData.minute * 6 }
                    }
                }
                Column {
                    x: 37; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 42
                    Text { width: parent.width; elide: Text.ElideRight; text: modelData.name; color: part.t.text; font.family: part.t.font; font.pixelSize: Theme.fs(10.5) }
                    Text {
                        text: modelData.hm + (modelData.dayDiff > 0 ? " +1" : modelData.dayDiff < 0 ? " −1" : "")
                        color: part.t.text; font.family: part.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; font.features: { "tnum": 1 }
                    }
                }
            }
        }
    }
    // The next alarm
    Rectangle {
        visible: !!part.next.at
        width: parent.width; height: 30
        radius: part.t.popRadius > 0 ? 7 : 0
        color: part.mono ? "transparent" : Qt.rgba(part.t.accent.r, part.t.accent.g, part.t.accent.b, 0.08)
        border.width: 1; border.color: part.mono ? part.t.text : Qt.rgba(part.t.accent.r, part.t.accent.g, part.t.accent.b, 0.25)
        PathIcon { x: 8; anchors.verticalCenter: parent.verticalCenter; size: 14; color: part.t.text; path: "M12 5.5a7.5 7.5 0 1 0 0 15a7.5 7.5 0 1 0 0-15z M12 9.5v3.5l2.5 1.5 M4.5 4.5L2.5 6.5 M19.5 4.5l2 2" }
        Text {
            x: 28; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 28 - inText.width - 14; elide: Text.ElideRight
            textFormat: Text.StyledText
            text: (part.next.snoozed ? qsTr("Snoozed until <b>%1</b>") : qsTr("Next alarm: <b>%1</b>")).arg(Say.date(new Date(part.next.at || 0), "dddd") + " " + Say.clock(new Date(part.next.at || 0)))
                  + (part.next.name ? " · " + part.next.name : "")
            color: part.t.text; font.family: part.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Text {
            id: inText
            anchors.right: parent.right; anchors.rightMargin: 9; anchors.verticalCenter: parent.verticalCenter
            text: {
                const m = Math.max(1, Math.round(((part.next.at || 0) - part.now) / 60000))
                return m < 60 ? qsTr("in %1 min").arg(m) : qsTr("in %1 h %2 min").arg(Math.floor(m / 60)).arg(m % 60)
            }
            color: part.t.muted; font.family: part.t.font; font.pixelSize: Theme.fs(10.5)
        }
    }
}
