import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// The Lent tag (the board LendDesktop): brass, in the middle of the top bar,
// with a brass line along the bar's bottom, on every look and over full screen
// windows too (the overlay layer). A click opens the Lent card. A child's shows
// the minutes left big.
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    width: Screen.width
    height: Shell.barHeight + 2
    readonly property var st: Lend.status
    readonly property double until: Number(st.until || 0)
    readonly property int left: Lend.minutesLeft
    readonly property bool repair: st.kind === "others" && st.preset === "repair"
    readonly property bool child: Lend.child
    readonly property bool soon: left >= 0 && left <= 90
    signal opened()

    Component.onCompleted: {
        // (exclusive zone -1: over the top bar, not pushed below it)
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop | Layer.AnchorLeft | Layer.AnchorRight, -1, Layer.KeyboardNone, "zirah-lent", 0, 0, 0, 0)
        updateInput()
        presence.ready = true
    }
    Presence { id: presence; window: win; linger: 0; shown: Lend.borrower }
    function updateInput() { Layer.setInputRect(win, Math.round(tag.x), Math.round(tag.y), Math.ceil(tag.width), Math.ceil(tag.height)) }
    onWidthChanged: Qt.callLater(updateInput)
    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }

    // The brass line along the bar's bottom (Mono: dashed)
    Rectangle {
        visible: !LendLook.mono
        y: Shell.barHeight - 1
        width: parent.width; height: 3
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: LendLook.brass2 }
            GradientStop { position: 0.5; color: LendLook.brass }
            GradientStop { position: 1; color: LendLook.brass2 }
        }
    }
    Row {
        visible: LendLook.mono
        y: Shell.barHeight - 1
        spacing: 4
        Repeater {
            model: Math.ceil(win.width / 10)
            delegate: Rectangle { width: 6; height: 3; color: LendLook.pen }
        }
    }

    LendTagPill {
        id: tag
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.round((Shell.barHeight - height) / 2)
        fontSize: 12
        text: win.st.state === "timeup" ? qsTr("Lent to %1 · time’s up").arg(Lend.name)
            : win.child && win.left >= 0 ? qsTr("Lent to %1 ·").arg(Lend.name)
            : win.soon ? qsTr("Lent to %1 · %2 min left").arg(Lend.name).arg(win.left)
            : win.until > 0 ? qsTr("Lent to %1 · until %2").arg(Lend.name).arg(Lend.timeText(win.until))
            : win.repair ? qsTr("Lent to %1 · Others: Repair shop").arg(Lend.name)
            : qsTr("Lent to %1 · until %2 takes it back").arg(Lend.name).arg(Lend.ownerFirst)
        big: win.st.state !== "timeup" && win.child && win.left >= 0 ? (win.soon ? String(win.left) : qsTr("until %1", "a time of day: until 14:00").arg(Lend.timeText(win.until))) : ""
        after: big !== "" && win.soon ? qsTr("min left") : ""
        onHeightChanged: Qt.callLater(win.updateInput)
        onWidthChanged: Qt.callLater(win.updateInput)
        Accessible.role: Accessible.Button
        Accessible.name: text + " " + big + " " + after
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: win.opened()
        }
    }
}
