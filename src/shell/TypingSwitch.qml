import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// Ctrl+Space (canvas board TypingCJK, step "Switching"): for a moment after
// it, a strip of the ways to type with the one you landed on marked, and
// "Ctrl Space: next way to type". One choice for every window (Fcitx's
// shared state), so it never changes behind your back. Never takes the
// keyboard or the pointer.
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray" || mono
    readonly property bool shown: Typing.switching && Typing.methods.length > 1
    readonly property int tile: 78
    width: Math.max(360, Typing.methods.length * (tile + 8) + 40)
    height: 150

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorBottom, -1, Layer.KeyboardNone, "zirah-typing-switch", 0, 0, 220, 0)
        Layer.setInputRect(win, 0, 0, 1, 1)
        presence.ready = true
    }
    // Made at the first Ctrl+Space (MainParts.qml), on the screen while switching
    Presence { id: presence; window: win; shown: win.shown }
    onShownChanged: repaint.kick()
    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }

    Item {
        anchors.fill: parent
        opacity: win.shown ? 1 : 0
        Behavior on opacity { enabled: !Shell.reduceMotion; NumberAnimation { duration: Theme.durFast } }
        Glass { kind: "pop"; anchors.fill: card }
        Item {
            id: card
            x: 10; y: 10; width: parent.width - 20; height: parent.height - 20
            Row {
                id: tiles
                anchors.horizontalCenter: parent.horizontalCenter
                y: 14
                spacing: 8
                Repeater {
                    model: Typing.methods
                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool on: modelData.id === Typing.current
                        width: win.tile; height: 76
                        radius: win.square ? 0 : 10
                        color: on ? (win.mono ? "transparent" : Qt.alpha(win.t.accent, 0.12)) : "transparent"
                        border.width: on ? 2 : 0
                        border.color: win.mono ? win.t.text : win.t.accent
                        Accessible.role: Accessible.ListItem
                        Accessible.name: modelData.name + (on ? qsTr(", in use") : "")
                        Rectangle {
                            id: badge
                            visible: !bigFlag.shown
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 8; width: 32; height: 28
                            radius: win.square ? 0 : 7
                            color: parent.on ? (win.mono ? win.t.text : win.t.accent) : (win.mono ? "transparent" : win.t.segBg)
                            border.width: win.mono ? 1 : 0; border.color: win.t.text
                            Text { anchors.centerIn: parent; text: modelData.short; color: parent.parent.on ? win.t.onAccent : win.t.text
                                   font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                        }
                        // Its flag, as on the bar (the canvas board "KeyboardFlag", step "Ctrl+Space")
                        FlagPicture {
                            id: bigFlag
                            readonly property bool shown: (modelData.flag || "") !== "" && ready && Shell.topBar.keyboard !== "letters"
                            visible: shown
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 8; height: 26; width: Math.round(height * aspect)
                            code: modelData.flag || ""
                            mono: win.mono
                            Text {
                                visible: (modelData.tag || "") !== ""
                                anchors { left: parent.right; leftMargin: 2; bottom: parent.bottom }
                                text: modelData.tag || ""; color: win.t.text
                                font.family: win.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.Bold
                            }
                        }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; y: 42; width: parent.width - 6; horizontalAlignment: Text.AlignHCenter
                               elide: Text.ElideRight; text: modelData.name.split(" (")[0]; color: win.t.text
                               font.family: win.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; y: 57; width: parent.width - 6; horizontalAlignment: Text.AlignHCenter
                               elide: Text.ElideRight; text: modelData.sub; color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(10) }
                    }
                }
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom; anchors.bottomMargin: 10
                spacing: 5
                component Cap: Rectangle {
                    property alias label: capText.text
                    width: capText.implicitWidth + 12; height: 18; radius: win.square ? 0 : 4
                    color: win.mono ? "transparent" : win.t.segBg; border.width: 1; border.color: win.mono ? win.t.text : win.t.divider
                    Text { id: capText; anchors.centerIn: parent; color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold }
                }
                Cap { label: qsTr("Ctrl") }
                Cap { label: qsTr("Space") }
                Text { height: 18; verticalAlignment: Text.AlignVCenter; text: qsTr("next way to type · keep Ctrl down to go on")
                       color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11) }
            }
        }
    }
}
