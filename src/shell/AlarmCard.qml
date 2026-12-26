import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// An alarm ringing (Zirah Clocks' board "Ringing"): a big card over
// everything, its own path and not a notification, so Do Not Disturb never
// holds it. The time, its name, the sound getting louder, a big Snooze and
// Stop. Space snoozes, Escape stops; if nobody answers it stops by itself and
// leaves a "Missed alarm" note. While the screen is shared or recorded the
// card says only "Alarm". The lock screen draws its own (src/lock).
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    width: 560
    height: 330
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.popRadius === 0
    readonly property var ring: Clocks.alarmRing
    readonly property bool ringing: ring.key !== undefined
    readonly property bool shared: Notifications.quietReason === "sharing"
    readonly property double now: (Clocks.alarmRing, Date.now())

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorNone, -1, Layer.KeyboardNone, "zirah-alarm")
        ringState()
        presence.ready = true
    }
    // Made when an alarm first rings (MainParts.qml), on the screen while one does
    Presence { id: presence; window: win; shown: win.ringing }
    onRingingChanged: ringState()
    function ringState() {
        // The keyboard while it rings (Space, Escape), nothing otherwise
        Layer.setKeyboard(win, ringing ? Layer.KeyboardExclusive : Layer.KeyboardNone)
        if (ringing) { Layer.setInputRect(win, card.x, card.y, card.width, card.height); card.forceActiveFocus() }
        else Layer.setInputRect(win, 0, 0, 1, 1)
        repaint.kick()
    }
    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }

    Glass {
        id: card
        kind: "menu"
        anchors.fill: parent
        anchors.margins: 12
        opacity: win.ringing ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.dur } }
        focus: win.ringing
        Keys.onSpacePressed: Clocks.snooze(win.ring.key)
        Keys.onEscapePressed: Clocks.stop(win.ring.key)
        Accessible.role: Accessible.AlertMessage
        Accessible.name: win.shared ? qsTr("Alarm") : qsTr("Alarm %1 %2").arg(Say.clock(new Date(win.ring.at || 0))).arg(win.ring.name || "")

        Column {
            x: 24; y: 20
            width: parent.width - 48
            spacing: 10
            Item {
                width: parent.width; height: 24
                Row {
                    spacing: 8
                    anchors.verticalCenter: parent.verticalCenter
                    FxIcon { iconId: "clocks"; size: 22; anchors.verticalCenter: parent.verticalCenter }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Alarm · Zirah Clocks"); color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5) }
                }
                Rectangle {
                    visible: Notifications.quiet
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    width: dndText.implicitWidth + 30; height: 24
                    radius: win.square ? 0 : 12
                    color: win.mono ? "transparent" : Qt.alpha(win.t.text, 0.07)
                    border.width: win.mono ? 1 : 0; border.color: win.t.text
                    PathIcon { x: 8; anchors.verticalCenter: parent.verticalCenter; size: 11; color: win.t.muted; path: "M6 16V11a6 6 0 0 1 9.6-4.8 M18 11v5l2 2H8 M10 21h4 M3 3l18 18" }
                    Text { id: dndText; x: 23; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Do Not Disturb is on: alarms ring anyway"); color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11) }
                }
            }
            Row {
                spacing: 18
                Text {
                    text: Say.clock(new Date(win.ring.at || 0))
                    color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(70); font.weight: Font.Bold
                    font.features: { "tnum": 1 }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text {
                        text: win.shared ? qsTr("Alarm") : (win.ring.name || qsTr("Alarm"))
                        color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.DemiBold
                    }
                    Text {
                        text: Say.date(new Date(win.ring.at || 0), "dddd d MMMM") + (win.ring.snoozes > 0 ? " · " + (win.ring.snoozes === 1 ? qsTr("snoozed once") : qsTr("snoozed %1 times").arg(win.ring.snoozes)) : "")
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                    }
                }
            }
            // The sound, getting louder
            Row {
                spacing: 12
                readonly property double since: win.ring.since || 0
                readonly property double level: {
                    const r = win.ring
                    if (!r.loud) return 0
                    const t = (win.now - (r.since || win.now)) / 1000
                    return r.rampSec > 0 ? r.loud * (0.25 + 0.75 * Math.min(1, t / r.rampSec)) : r.loud
                }
                Row {
                    id: wave
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    property int beat: 0
                    Timer { interval: 120; repeat: true; running: win.ringing && !Theme.reduceMotion; onTriggered: wave.beat++ }
                    Repeater {
                        model: 26
                        delegate: Rectangle {
                            required property int index
                            readonly property bool heard: index / 26 <= parent.parent.level
                            width: 3; radius: win.square ? 0 : 1.5
                            height: 4 + 18 * Math.abs(Math.sin((index + wave.beat) * 0.9)) * (heard ? 1 : 0.35)
                            anchors.verticalCenter: parent.verticalCenter
                            color: heard ? (win.mono ? win.t.text : win.t.accent) : Qt.alpha(win.t.text, 0.2)
                        }
                    }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    Text { text: (win.ring.soundName || "") + " · " + Say.digits(Math.round(parent.parent.level * 100) + "%"); color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12) }
                    Text {
                        visible: (win.ring.rampSec || 0) > 0 && win.now < (win.ring.since || 0) + win.ring.rampSec * 1000
                        text: qsTr("louder until %1").arg(Say.date(new Date((win.ring.since || 0) + (win.ring.rampSec || 0) * 1000), Say.clockFormat(true)))
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
            Row {
                width: parent.width
                spacing: 10
                Rectangle {
                    id: snoozeBtn
                    width: parent.width - stopBtn.width - 10; height: 46
                    radius: win.square ? 0 : 10
                    color: snoozeMouse.containsMouse ? Qt.darker(win.t.accent, 1.08) : win.t.accent
                    border.width: win.mono ? 2 : 0; border.color: win.t.text
                    Row {
                        anchors.centerIn: parent; spacing: 8
                        Text { anchors.verticalCenter: parent.verticalCenter; text: "z"; color: win.t.onAccent; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold; font.italic: true }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Snooze %1 min").arg(win.ring.snoozeMin || 9); color: win.t.onAccent; font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                    }
                    MouseArea { id: snoozeMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Clocks.snooze(win.ring.key) }
                    HoverTip { target: snoozeBtn; hovered: snoozeMouse.containsMouse; text: qsTr("Snooze") + " (Space)" }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Snooze")
                }
                Rectangle {
                    id: stopBtn
                    width: 150; height: 46
                    radius: win.square ? 0 : 10
                    color: stopMouse.containsMouse ? win.t.hover : "transparent"
                    border.width: 1; border.color: win.mono ? win.t.text : win.t.divider
                    Row {
                        anchors.centerIn: parent; spacing: 8
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; color: win.t.text; path: "M7 7h10v10H7z" }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Stop"); color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                    }
                    MouseArea { id: stopMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Clocks.stop(win.ring.key) }
                    HoverTip { target: stopBtn; hovered: stopMouse.containsMouse; text: qsTr("Stop") + " (Esc)" }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Stop")
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("Space snoozes, Escape stops. If nobody answers, it stops at %1 and leaves a note: “Missed alarm”.")
                          .arg(Say.clock(new Date((win.ring.since || 0) + (win.ring.ringSec || 600) * 1000)))
                color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
    }
}
