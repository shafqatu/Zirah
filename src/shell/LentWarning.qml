import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// 10 minutes left, 1 minute left (zirah-lendd's Warn): a card under the Lent
// tag with More time…, which switches to the owner's own lock screen, where they
// give it (never their password on this desktop). It never takes the keyboard.
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    width: 400
    height: Math.max(1, card.height + 16)
    readonly property int warning: Lend.warning
    property int seen: 0
    readonly property bool up: Lend.borrower && (warning === 10 || warning === 1) && seen !== warning
    readonly property double until: Number(Lend.status.until || 0)

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop, -1, Layer.KeyboardNone, "zirah-lent-warning", Shell.barHeight + 4, 0, 0, 0)
        Layer.setInputRect(win, 8, 8, width - 16, card.height)
        presence.ready = true
    }
    onWarningChanged: if (warning === 0) seen = 0
    Presence { id: presence; window: win; linger: 0; shown: win.up }
    onHeightChanged: Layer.setInputRect(win, 8, 8, width - 16, card.height)
    onUpChanged: if (up) { repaint.kick(); card.Accessible.announce(title.text + ". " + sub.text) }
    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }

    Glass {
        id: card
        kind: "menu"
        x: 8; y: 8
        width: win.width - 16
        height: col.implicitHeight + 28
        radius: LendLook.sheetRadius
        Accessible.role: Accessible.AlertMessage
        Accessible.name: title.text
        Row {
            id: col
            x: 16; y: 14
            width: parent.width - 32
            spacing: 12
            LendRing {
                size: 44
                value: win.warning === 1 ? 0.05 : 0.2
                big: ""
                small: ""
                key: true
            }
            Column {
                width: parent.width - 56
                spacing: 8
                Text {
                    id: title
                    text: win.warning === 1 ? qsTr("1 minute left") : qsTr("10 minutes left")
                    color: Theme.c.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold
                }
                Text {
                    id: sub
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: qsTr("Save what you’re doing. At %1 your apps pause and the screen locks until %2 takes it back or gives more time.").arg(Lend.timeText(win.until)).arg(Lend.ownerFirst)
                    color: Theme.c.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Row {
                    spacing: 8
                    PushButton { text: qsTr("More time…"); icon: LendLook.clockPath; fontSize: 12.5; enabled: !Lend.busy; onClicked: { win.seen = win.warning; Lend.giveBack("time") } }
                    PushButton { text: qsTr("OK"); fontSize: 12.5; onClicked: win.seen = win.warning }
                }
            }
        }
    }
}
