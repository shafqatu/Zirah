import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// A kept Partner back on their own desktop (the board LendDesktop, step Partner's
// desktop): a small card bottom right instead of Hello. It never takes the keyboard.
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    width: 300
    height: Math.max(1, card.height + 16)
    readonly property var w: LendDesk.welcome
    readonly property bool up: Lend.borrower && w.shown === true

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorBottom | Layer.AnchorRight, -1, Layer.KeyboardNone, "zirah-lent-welcome", 0, 16, 96, 0)
        Layer.setInputRect(win, 8, 8, width - 16, card.height)
        presence.ready = true
    }
    Presence { id: presence; window: win; linger: 0; shown: win.up }
    onHeightChanged: Layer.setInputRect(win, 8, 8, width - 16, card.height)
    onUpChanged: if (up) repaint.kick()
    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }

    Glass {
        id: card
        kind: "menu"
        x: 8; y: 8
        width: win.width - 16
        height: col.implicitHeight + 28
        radius: LendLook.sheetRadius
        Column {
            id: col
            x: 14; y: 14
            width: parent.width - 28
            spacing: 12
            Row {
                spacing: 10
                LendKeyBadge { size: 34 }
                Column {
                    width: col.width - 44
                    spacing: 2
                    Text {
                        text: qsTr("Welcome back, %1").arg(Lend.name)
                        color: Theme.c.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        readonly property double when: Number(win.w.when || 0)
                        text: when > 0 ? qsTr("Your desktop is as you left it on %1: %2 apps, %3 files.")
                                             .arg(new Date(when * 1000).toLocaleDateString(Qt.locale(), "d MMM")).arg(Number(win.w.apps || 0)).arg(Number(win.w.files || 0))
                                       : qsTr("Your desktop is as you left it.")
                        color: Theme.c.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
            }
            Item {
                width: parent.width; height: Math.max(20, kept.implicitHeight)
                Text {
                    id: kept
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - ok.width - 10
                    wrapMode: Text.Wrap
                    text: qsTr("Kept for you, locked between lendings")
                    color: Theme.c.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
                Text {
                    id: ok
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("OK")
                    color: LendLook.mono ? LendLook.pen : Theme.c.accent
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold
                    font.underline: true
                    Accessible.role: Accessible.Button
                    Accessible.name: text
                    MouseArea { anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: LendDesk.welcomeDone() }
                }
            }
        }
    }
}
