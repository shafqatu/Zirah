import QtQuick
import Zirah.Ui

// The title bar of a Zirah app window, as the design draws the Notes window:
// window buttons on the left, the title in the middle (between pinstripes in
// the classic themes) and an optional slot on the right, as wide as the
// buttons so the title stays centred. The app wires the signals to its window.
// On a desktop read from the right (Urdu, Pashto) the buttons are on the
// right: turned round with the window in an app that speaks the language,
// put there in one that doesn't yet (src/language).
//
// In a window opened just this once the compositor draws its chip over the end
// of the bar (src/decoration, deco-once.cpp), so nothing inside can leave it
// out. The app's own pieces stand before it, and the title keeps clear of it.
Item {
    id: bar
    property string title: ""
    property bool active: true
    property bool maximized: false
    property real radius: 0                 // top corners, 0 when maximized
    property bool windowButtons: true       // false: the window has its system's own (the Mac Whiteboard)
    // The app has much more on the right than the window has buttons on the
    // left (Terminal): a long title moves over rather than being cut short
    property bool titleSlides: false
    default property alias trailing: trailingSlot.data
    // Beside the window buttons: an app's back button (Control Panel). A Row,
    // so a hidden one takes no room.
    property alias leading: leadingSlot.data
    // The window's commands (CommandList.qml): the menu button comes first
    // beside the window buttons, and F10 opens its card
    property CommandList commands: null
    signal closeClicked()
    signal minimizeClicked()
    signal maximizeClicked()
    signal dragStarted()                    // start a system move
    readonly property var t: Theme.t
    readonly property bool buttonsRight: Say.desktopRightToLeft && !Say.rightToLeft
    height: 40

    // Background, rounded at the top only. Over a WindowBackdrop in the glassy
    // themes the bar is the backdrop itself (titleClear), as in USB Maker.
    property bool clear: false
    Item {
        anchors.fill: parent
        clip: true
        visible: !(bar.clear && bar.t.titleClear)
        Rectangle {
            width: parent.width; height: parent.height + bar.radius
            radius: bar.radius
            gradient: Gradient {
                GradientStop { position: 0; color: bar.t.toolGrad.length === 2 ? bar.t.toolGrad[0] : bar.t.toolBg }
                GradientStop { position: 1; color: bar.t.toolGrad.length === 2 ? bar.t.toolGrad[1] : bar.t.toolBg }
            }
        }
    }
    Rectangle { visible: !(bar.clear && bar.t.titleClear); anchors.bottom: parent.bottom; width: parent.width; height: 1; color: bar.t.toolBorder }

    // Empty space moves the window; a double click maximizes it. One move per
    // press, and none after a double click: maximizing moves the window under
    // the pointer while the button is still down, so the pointer's place in the
    // bar jumped by hundreds of pixels, which started a move - sometimes sent
    // after the button was already up, leaving the window stuck to the pointer
    // (11 Dec 2026).
    MouseArea {
        anchors.fill: parent
        property point pressAt
        property bool canDrag: false
        onPressed: (e) => { pressAt = Qt.point(e.x, e.y); canDrag = true }
        onReleased: canDrag = false
        onCanceled: canDrag = false
        onPositionChanged: (e) => {
            if (pressed && canDrag && (Math.abs(e.x - pressAt.x) > 3 || Math.abs(e.y - pressAt.y) > 3)) {
                canDrag = false
                bar.dragStarted()
            }
        }
        onDoubleClicked: { canDrag = false; bar.maximizeClicked() }
    }

    WindowButtons {
        id: buttons
        visible: bar.windowButtons
        x: bar.buttonsRight ? bar.width - 12 - width : 12; anchors.verticalCenter: parent.verticalCenter
        reversed: bar.buttonsRight
        active: bar.active
        maximized: bar.maximized
        onCloseClicked: bar.closeClicked()
        onMinimizeClicked: bar.minimizeClicked()
        onMaximizeClicked: bar.maximizeClicked()
    }

    MenuButton {
        id: menuButton
        visible: bar.commands !== null
        commands: bar.commands
        x: bar.buttonsRight ? bar.width - 24 - buttons.width - width : 24 + buttons.width
        anchors.verticalCenter: parent.verticalCenter
    }
    readonly property real menuRoom: menuButton.visible ? menuButton.width + 6 : 0
    Shortcut {
        sequence: "F10"
        enabled: bar.commands !== null && bar.commands.menuKey
        onActivated: bar.commands.toggle(menuButton, true)
    }

    Row {
        id: leadingSlot
        x: bar.buttonsRight ? bar.width - 24 - buttons.width - bar.menuRoom - width : 24 + buttons.width + bar.menuRoom
        anchors.verticalCenter: parent.verticalCenter
        layoutDirection: bar.buttonsRight ? Qt.RightToLeft : Qt.LeftToRight
        spacing: 6
    }

    readonly property real buttonsSide: buttons.width + (menuButton.visible ? menuButton.width + 12 : 0)
                                        + (leadingSlot.width > 0 ? leadingSlot.width + (menuButton.visible ? 6 : 12) : 0)
    readonly property real trailingSide: trailingSlot.childrenRect.width + chipRoom
    readonly property real sideWidth: Math.max(buttonsSide, trailingSide)

    // The chip's width by the compositor's own sums (once_chip_width, place):
    // its words, or the hourglass alone in a small window; and 8 px after it.
    TextMetrics {
        id: chipWords
        text: Theme.once ? qsTr("Just this once") : ""
        // The theme's own font: the compositor doesn't know the person's
        font.family: ({ "unix": "IBM Plex Sans", "gray": "Chivo", "mono": "Atkinson Hyperlegible" })[bar.t.style] || "Inter"
        font.pixelSize: 12; font.weight: Font.DemiBold
    }
    readonly property real chipRoom: {
        if (!Theme.once) return 0
        const full = Math.min(200, Math.ceil(chipWords.advanceWidth)) + 39
        return bar.width >= Math.max(260, full + 110) ? full + 8 : bar.width >= 131 ? 31 + 8 : 0
    }
    // With the chip (or titleSlides) the two sides are far from the same: the title
    // has all the room between them, and is in the middle of the bar when it fits there
    readonly property bool uneven: Theme.once || titleSlides
    readonly property real titleRoom: uneven ? bar.width - 2 * (12 + 24) - buttonsSide - trailingSide
                                                 : bar.width - 2 * (12 + sideWidth + 40)
    readonly property real titleShift: {
        if (!uneven) return 0
        const over = titleText.width / 2 + 12 + 24 + trailingSide - bar.width / 2
        return buttonsRight ? Math.max(0, over) : Math.min(0, -over)
    }

    Stripes {
        anchors.left: parent.left; anchors.leftMargin: 12 + (bar.uneven ? (bar.buttonsRight ? bar.trailingSide : bar.buttonsSide) : bar.sideWidth) + 16
        anchors.right: titleText.left; anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        height: 11
    }
    // The title's full width, measured apart: an elided Text's own implicitWidth
    // can follow its width, which loops in narrow windows.
    TextMetrics { id: titleMetrics; text: bar.title; font: titleText.font }
    Text {
        id: titleText
        anchors.centerIn: parent
        anchors.horizontalCenterOffset: bar.titleShift
        width: Math.max(0, Math.min(Math.ceil(titleMetrics.advanceWidth) + leftPadding + rightPadding + 1, bar.titleRoom))
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideMiddle
        text: bar.title
        color: bar.clear && bar.t.titleClear ? bar.t.winText : bar.t.toolText
        opacity: bar.active ? 1 : 0.6
        font.family: bar.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        // In the striped themes the title sits on a plain band
        leftPadding: bar.t.stripeA !== "" ? 8 : 0
        rightPadding: leftPadding
        Rectangle { z: -1; anchors.fill: parent; visible: bar.t.stripeA !== ""; color: bar.t.toolBg }
    }
    Stripes {
        anchors.left: titleText.right; anchors.leftMargin: 8
        anchors.right: parent.right; anchors.rightMargin: 12 + (bar.uneven ? (bar.buttonsRight ? bar.buttonsSide : bar.trailingSide) : bar.sideWidth) + 16
        anchors.verticalCenter: parent.verticalCenter
        height: 11
    }

    Item {
        id: trailingSlot
        anchors.right: bar.buttonsRight ? undefined : parent.right; anchors.rightMargin: 12 + bar.chipRoom
        anchors.left: bar.buttonsRight ? parent.left : undefined; anchors.leftMargin: 12 + bar.chipRoom
        anchors.top: parent.top; anchors.bottom: parent.bottom
        width: childrenRect.width
    }
}
