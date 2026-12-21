import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// A timer that's done (Zirah Clocks' board "Timer done"): a banner top
// right, over Do Not Disturb (timers ring anyway: you set them yourself),
// with +1 min, +5 min and Stop. It rings a minute; unanswered, it leaves
// "Timer done" in the clock's list. It never takes the keyboard.
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    width: 392
    height: Math.max(1, col.implicitHeight + 16)
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.popRadius === 0
    readonly property var rings: Clocks.timerRings
    readonly property bool shared: Notifications.quietReason === "sharing"

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop | Layer.AnchorRight, -1, Layer.KeyboardNone, "zirah-timers", 44, 10, 0, 0)
        updateInput()
        presence.ready = true
    }
    // Made when a timer first rings (MainParts.qml), on the screen while one does
    Presence { id: presence; window: win; shown: win.rings.length > 0 }
    function updateInput() { Layer.setInputRect(win, 0, 0, rings.length ? win.width : 1, rings.length ? win.height : 1) }
    onRingsChanged: {
        Qt.callLater(updateInput)
        repaint.kick()
    }
    onHeightChanged: Qt.callLater(updateInput)
    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }

    Column {
        id: col
        x: 8; y: 8
        width: parent.width - 16
        spacing: 8
        Repeater {
            model: win.rings
            delegate: Glass {
                id: card
                required property var modelData
                kind: "menu"
                width: col.width
                height: body.implicitHeight + 26
                Accessible.role: Accessible.AlertMessage
                Accessible.name: qsTr("%1: time’s up").arg(card.modelData.name)
                Column {
                    id: body
                    x: 14; y: 13
                    width: parent.width - 28
                    spacing: 6
                    Row {
                        width: parent.width
                        FxIcon { iconId: "clocks"; size: 18; anchors.verticalCenter: parent.verticalCenter }
                        Text { leftPadding: 7; width: parent.width - 18 - 50; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Zirah Clocks · Timer"); color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11) }
                        Text { width: 50; horizontalAlignment: Text.AlignRight; anchors.verticalCenter: parent.verticalCenter; text: Say.date(new Date(card.modelData.at), "HH:mm"); color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11) }
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: win.shared ? qsTr("A timer is done") : qsTr("%1: time’s up").arg(card.modelData.name)
                        color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        readonly property int mins: Math.round((card.modelData.seconds || 0) / 60)
                        text: (card.modelData.seconds ? (mins >= 1 ? (mins === 1 ? qsTr("1 minute") : qsTr("%1 minutes").arg(mins))
                                                                   : (card.modelData.seconds === 1 ? qsTr("1 second") : qsTr("%1 seconds").arg(card.modelData.seconds))) + ", " : "")
                              + qsTr("started at %1. Ringing for a minute.").arg(Say.date(new Date(card.modelData.at - (card.modelData.seconds || 0) * 1000), "HH:mm"))
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Row {
                        anchors.right: parent.right
                        spacing: 6
                        Repeater {
                            model: [{ label: qsTr("+1 min"), act: "add", s: 60 }, { label: qsTr("+5 min"), act: "add", s: 300 }, { label: qsTr("Stop"), act: "stop", s: 0, primary: true }]
                            delegate: Rectangle {
                                required property var modelData
                                width: bl.implicitWidth + 22; height: 28
                                radius: win.square ? 0 : 7
                                color: modelData.primary ? win.t.accent : (bmouse.containsMouse ? win.t.hover : "transparent")
                                border.width: modelData.primary ? 0 : 1; border.color: win.t.divider
                                Text { id: bl; anchors.centerIn: parent; text: modelData.label; color: modelData.primary ? win.t.onAccent : win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                                MouseArea { id: bmouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Clocks.timer(card.modelData.id, modelData.act, modelData.s) }
                                Accessible.role: Accessible.Button
                                Accessible.name: modelData.label
                            }
                        }
                    }
                }
            }
        }
    }
}
