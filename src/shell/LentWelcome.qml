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
                        readonly property int apps: Number(win.w.apps || 0)
                        readonly property int files: Number(win.w.files || 0)
                        // (only what there is: "2 apps and 1 file", "1 file", or nothing)
                        readonly property string appsText: apps === 1 ? qsTr("1 app") : qsTr("%1 apps").arg(apps)
                        readonly property string filesText: files === 1 ? qsTr("1 file") : qsTr("%1 files").arg(files)
                        readonly property string counted: apps > 0 && files > 0 ? qsTr("%1 and %2").arg(appsText).arg(filesText)
                                                        : apps > 0 ? appsText : files > 0 ? filesText : ""
                        readonly property string day: Say.day(new Date(when * 1000), new Date(when * 1000).getFullYear() !== new Date().getFullYear())
                        text: when > 0 && counted !== "" ? qsTr("Your desktop is as you left it on %1: %2.").arg(day).arg(counted)
                            : when > 0 ? qsTr("Your desktop is as you left it on %1.").arg(day)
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
