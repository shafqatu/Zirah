import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// What the friend asks: to use the mouse and keyboard (board HelpGet, "May
// I"), or to give a file. Only the person at this computer can answer, with
// the mouse in front of it; nobody who answers means no. It never takes the
// keyboard, so typing can't answer it by accident, and its buttons rest for a
// moment, so a click on its way to something else can't either.
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    readonly property var t: Theme.t
    readonly property int spare: 8
    readonly property bool asking: FriendHelp.live && FriendHelp.asks !== ""
    property string kind: "use"          // (kept while it goes away)
    property var file: ({})
    property bool awake: false
    // The card is laid out by its own width, never by the window's: Wayfire first gives a
    // new window no size at all (Qt makes it 1 x 1), and a height that followed the width
    // then asked for a window one point wide, and got it
    readonly property int wide: 382
    readonly property int tall: Math.ceil(col.implicitHeight) + 40
    width: wide + 2 * spare
    height: tall + 2 * spare
    readonly property string who: FriendHelp.name
    function settle() {
        kind = FriendHelp.asks
        if (kind === "file") file = FriendHelp.file
        Shell.polishNow(win)
        Layer.setInputRect(win, spare, spare, wide, tall)
        awake = false
        rest.restart()
        repaint.kick()
    }
    Timer { id: rest; interval: 700; onTriggered: win.awake = true }
    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop | Layer.AnchorRight, -1, Layer.KeyboardNone, "zirah-capture-hidden-friend-ask", Shell.barHeight + 82 - spare, 24 - spare)
        presence.ready = true
    }
    Presence { id: presence; window: win; shown: win.asking; onBeforeShow: win.settle() }
    onVisibleChanged: if (visible) card.Accessible.announce(head.text)
    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }

    readonly property var keep: kind === "file"
        ? [[FriendLook.icons.file, qsTr("It goes into Downloads. Nothing opens by itself")], [FriendLook.icons.eye, qsTr("%1 sees only that you took it").arg(who)]]
        : [[FriendLook.icons.key, qsTr("Your passwords stay covered")], [FriendLook.icons.shield, qsTr("Administrator questions wait for you, here")],
           [FriendLook.icons.hand, qsTr("Move your own mouse, and it’s yours again")], [FriendLook.icons.clock, qsTr("It ends by itself after 10 minutes")]]

    FriendShadow { of: card }
    Rectangle {
        id: card
        visible: win.asking
        x: win.spare; y: win.spare
        width: win.wide; height: win.tall
        radius: win.t.popRadius
        color: FriendLook.mono ? FriendLook.paper : FriendLook.dk ? "#2C2C30" : win.t.popSolid ?? win.t.popBg
        border.width: FriendLook.mono ? 2 : 1; border.color: win.t.popBorder
        Accessible.role: Accessible.Dialog
        Accessible.name: head.text
        Column {
            id: col
            x: 20; y: 20; width: win.wide - 40
            spacing: 15
            Row {
                width: parent.width; spacing: 14
                FriendFace { id: face; size: 48; name: win.who }
                Text {
                    id: head
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - face.width - 14
                    text: win.kind === "file" ? qsTr("%1 has a file for you").arg(win.who) : qsTr("Let %1 use your mouse and keyboard?").arg(win.who)
                    textFormat: Text.PlainText; wrapMode: Text.Wrap
                    color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.Bold; lineHeight: 1.1
                }
            }
            Text {
                visible: win.kind === "file"
                width: parent.width; wrapMode: Text.WrapAnywhere; maximumLineCount: 3; elide: Text.ElideRight
                text: "%1 · %2".arg(win.file.name ?? "").arg(win.sized(win.file.size ?? 0)); textFormat: Text.PlainText
                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
            }
            Column {
                width: parent.width; spacing: 11
                Repeater {
                    model: win.keep
                    delegate: Row {
                        id: line
                        required property var modelData
                        width: parent.width; spacing: 12
                        PathIcon { id: glyph; anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 2; path: line.modelData[0]; color: FriendLook.samInk }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 30; wrapMode: Text.Wrap
                            text: line.modelData[1]; textFormat: Text.PlainText
                            color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                        }
                    }
                }
            }
            Flow {
                width: parent.width; spacing: 8; topPadding: 2
                layoutDirection: Say.rightToLeft ? Qt.LeftToRight : Qt.RightToLeft
                PushButton { primary: true; fontSize: 12.5; text: win.kind === "file" ? qsTr("No, thanks") : FriendHelp.may === "see" ? qsTr("Only see") : qsTr("Keep pointing"); onClicked: if (win.awake) FriendHelp.answer(false) }
                PushButton { fontSize: 12.5; text: win.kind === "file" ? qsTr("Take it") : qsTr("Let %1 use it").arg(FriendLook.plain(win.who)); onClicked: if (win.awake) FriendHelp.answer(true) }
            }
        }
    }
    function sized(bytes) {
        const mb = bytes / 1000000
        return Say.digits(mb >= 1 ? qsTr("%1 MB").arg(mb.toFixed(1)) : qsTr("%1 KB").arg(Math.max(1, Math.round(bytes / 1000))))
    }
}
