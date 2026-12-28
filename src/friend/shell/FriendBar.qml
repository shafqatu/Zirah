import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// The bar at the top while a friend is there: who, what they may do and see,
// how long already; lend the mouse, pause, stop. It stays as long as they can
// see anything, over full screen windows too. While the friend has the mouse
// and keys it's red, wider, and says never to type a password then.
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    readonly property var t: Theme.t
    readonly property int spare: 8
    readonly property string who: FriendHelp.name
    readonly property bool use: FriendHelp.may === "use"
    readonly property int tall: use ? 72 : 56
    // (after a call or a message the friend may see and point, never more: friendhelp.h)
    readonly property bool lendable: !(FriendHelp.risky && FriendHelp.may === "point")
    readonly property string warn: qsTr("Never type a password, a PIN or bank details while %1 is in.").arg(who)
    readonly property string what: FriendHelp.window !== "" ? qsTr("Only the window “%1”").arg(FriendHelp.window) : qsTr("The whole screen")
    readonly property string soFar: FriendHelp.minutes < 1 ? qsTr("just started") : FriendHelp.minutes === 1 ? qsTr("1 minute so far") : qsTr("%n minutes so far", "", FriendHelp.minutes)
    readonly property string title: FriendHelp.gone ? qsTr("%1 sees nothing: that window is closed").arg(who)
        : FriendHelp.paused ? qsTr("Paused: %1 sees nothing").arg(who)
        : use ? qsTr("%1 can use your mouse and keyboard").arg(who)
        : FriendHelp.may === "see" ? qsTr("%1 can see").arg(who) : qsTr("%1 can see and point").arg(who)
    readonly property string sub: FriendHelp.gone ? qsTr("Only the window “%1” was shown. The rest never was").arg(FriendHelp.window)
        : FriendHelp.file.percent !== undefined && FriendHelp.asks !== "file" ? qsTr("“%1” is on its way to Downloads · %2").arg(FriendHelp.file.name).arg(Say.digits(FriendHelp.file.percent + " %"))
        : FriendHelp.shaky ? qsTr("The connection is weak just now")
        : FriendHelp.backNow ? qsTr("You moved your mouse, so it’s yours alone again")
        : use ? qsTr("Move your own mouse, and it’s yours again · %1 left").arg(FriendLook.clock(FriendHelp.useLeft))
        : what + " · " + soFar
    width: Math.min(use ? 900 : 700, Screen.width - 40) + 2 * spare
    height: tall + 2 * spare

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop, -1, Layer.KeyboardNone, "zirah-capture-hidden-friend-bar", Math.max(4, Shell.barHeight + 12 - spare))
        Layer.setInputRect(win, spare, spare, width - 2 * spare, tall)
        presence.ready = true
    }
    Presence { id: presence; window: win; linger: 0; shown: FriendHelp.live }
    onWidthChanged: Layer.setInputRect(win, spare, spare, width - 2 * spare, tall)
    onHeightChanged: Layer.setInputRect(win, spare, spare, width - 2 * spare, tall)
    onUseChanged: if (use && visible) bar.Accessible.announce(title + ". " + warn)
    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }
    onVisibleChanged: if (visible) { repaint.kick(); bar.Accessible.announce(title + ". " + qsTr("%1 stops it.").arg(FriendHelp.stopKeys)) }

    FriendShadow { of: bar }
    Rectangle {
        id: bar
        x: win.spare; y: win.spare
        width: win.width - 2 * win.spare; height: win.tall
        radius: FriendLook.square ? 0 : 14
        color: FriendLook.mono ? FriendLook.paper : win.use ? (FriendLook.dk ? "#3A1C1F" : FriendLook.unix ? "#E6C9C9" : FriendLook.gray ? "#F7DCDC" : "#FEF2F2")
             : FriendLook.dk ? "#2C2C30" : win.t.popSolid ?? win.t.popBg
        border.width: FriendLook.mono || win.use ? 2 : 1; border.color: win.use ? FriendLook.full(FriendLook.red) : win.t.popBorder
        Accessible.role: Accessible.StaticText
        Accessible.name: win.title + ". " + (win.use ? win.warn + " " : "") + win.sub
        FriendFace { id: face; x: 10; anchors.verticalCenter: parent.verticalCenter; size: 36; name: win.who; asleep: FriendHelp.paused || FriendHelp.gone }
        Column {
            id: words
            anchors.verticalCenter: parent.verticalCenter
            x: face.x + face.width + 12
            width: buttons.x - x - 12
            spacing: 1
            Text {
                width: parent.width; elide: Text.ElideRight
                text: win.title; textFormat: Text.PlainText
                color: win.use ? FriendLook.badInk : win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
            }
            Text {
                visible: win.use
                width: parent.width; elide: Text.ElideRight
                text: win.warn; textFormat: Text.PlainText
                color: FriendLook.badInk; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width; elide: Text.ElideRight
                text: win.sub; textFormat: Text.PlainText
                color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11.5); font.features: { "tnum": 1 }
            }
        }
        Row {
            id: buttons
            anchors.verticalCenter: parent.verticalCenter
            x: parent.width - width - 12
            spacing: 8
            PushButton {
                visible: !FriendHelp.paused && !FriendHelp.gone && win.lendable
                fontSize: 12.5
                text: win.use ? qsTr("Take it back") : FriendHelp.may === "see" ? qsTr("Let %1 point").arg(FriendLook.plain(win.who)) : qsTr("Let %1 use it").arg(FriendLook.plain(win.who))
                onClicked: win.use ? FriendHelp.takeBack() : FriendHelp.may === "see" ? FriendHelp.letPoint() : FriendHelp.lendMouse()
            }
            PushButton { visible: !FriendHelp.gone; fontSize: 12.5; text: FriendHelp.paused ? qsTr("Go on") : qsTr("Pause"); onClicked: FriendHelp.pause(!FriendHelp.paused) }
            PushButton {
                id: stop
                danger: true; fontSize: 12.5
                text: qsTr("Stop")
                Accessible.description: FriendHelp.stopKeys
                onClicked: FriendHelp.stop()
            }
        }
    }
}
