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
//
// Maximized on the main screen, the window reaches the top of the screen
// (src/decoration, reach_top) and this bar shares the top bar's row (0.9.7,
// the board "Window headroom"): as high as the top bar, in its colours, with
// everything between the top bar's two ends (BarRoom.qml); the top bar draws
// only its items there. In full screen it goes, and comes over the page while
// the pointer is at the top edge.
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
    // In place of the title: an app's own (Files' path, Notes' menus). The
    // title is still the window's name for the top bar and the switcher.
    property alias middle: middleSlot.data
    // (one that's hidden for now gives the title back: Files side by side)
    readonly property bool hasMiddle: middleSlot.visibleChildren.length > 0
    // The window's commands (CommandList.qml): the menu button comes first
    // beside the window buttons, and F10 opens its card
    property CommandList commands: null
    signal closeClicked()
    signal minimizeClicked()
    signal maximizeClicked()
    signal dragStarted()                    // start a system move
    readonly property var t: Theme.t
    readonly property bool buttonsRight: Say.desktopRightToLeft && !Say.rightToLeft

    // ---- the window it's in: up in the top bar's row, or full screen ----
    readonly property var win: Window.window
    readonly property bool fullScreen: !!win && win.visibility === Window.FullScreen && !ownFull
    // (the app's own full screen, as Pictures and Video have, is the app's to draw)
    property bool ownFull: false
    // (asked once the window is made: an app's list may name things made after its title bar)
    function lookForOwnFull() {
        try { ownFull = !!commands && commands.given().some(e => e && e.id === "fullScreen") } catch (e) { ownFull = false }
    }
    onCommandsChanged: Qt.callLater(lookForOwnFull)
    Component.onCompleted: Qt.callLater(lookForOwnFull)
    readonly property bool joined: BarRoom.join && !!win && win.visibility === Window.Maximized
                                   && !!win.screen && win.screen.name === BarRoom.screenName
                                   && win.height >= win.screen.height - 8
    // The top bar's ends on this window's left and right: its start is where
    // reading starts, and a turned window is mirrored
    readonly property bool endOnLeft: Say.desktopRightToLeft !== Say.rightToLeft
    readonly property real edgeL: joined ? (endOnLeft ? BarRoom.barEnd : BarRoom.barStart) : 0
    readonly property real edgeR: joined ? (endOnLeft ? BarRoom.barStart : BarRoom.barEnd) : 0
    // The row's height out of the bar's row (Whiteboard's is 38); in it, the bar's
    property real normalHeight: 40
    readonly property real rowHeight: joined ? BarRoom.barHeight : normalHeight
    height: fullScreen ? 0 : rowHeight
    z: fullScreen ? 50 : 0
    // What's written and drawn on it: the top bar's colour in its row
    readonly property color ink: joined ? t.barText : (clear && t.titleClear ? t.winText : t.toolText)
    readonly property color inkMuted: joined ? Qt.alpha(t.barText, 0.62) : (clear && t.titleClear ? t.winMuted : t.toolMuted)

    // Background, rounded at the top only. Over a WindowBackdrop in the glassy
    // themes the bar is the backdrop itself (titleClear), as in USB Maker.
    property bool clear: false

    // Full screen: the pointer against the top edge brings the bar over the page
    property bool peek: false
    MouseArea {
        id: topEdge
        visible: bar.fullScreen
        width: bar.width; height: 2
        hoverEnabled: true
        acceptedButtons: Qt.NoButton
        onContainsMouseChanged: if (containsMouse) { bar.peek = true; peekEnd.stop() }
    }
    Timer {
        id: peekEnd
        interval: 600
        onTriggered: bar.peek = false
    }
    readonly property bool held: topEdge.containsMouse || rowHover.hovered || (!!commands && commands.shown)
    onHeldChanged: if (!held && peek) peekEnd.restart(); else peekEnd.stop()
    onFullScreenChanged: { peek = false; peekEnd.stop() }

    Item {
        id: row
        width: bar.width
        height: bar.rowHeight
        y: bar.fullScreen && !bar.peek ? -height - 10 : 0
        visible: !bar.fullScreen || bar.peek || y > -height - 10
        Behavior on y { enabled: bar.fullScreen; NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
        HoverHandler { id: rowHover; enabled: bar.fullScreen }

    // In full screen it lies over the page: solid, with a soft edge below
    Rectangle {
        visible: bar.fullScreen
        anchors.fill: parent
        color: bar.t.titleClear ? bar.t.winSolid : bar.t.toolBg
        Rectangle {
            anchors.top: parent.bottom; width: parent.width; height: 8
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.rgba(0, 0, 0, bar.t.style === "mono" ? 0 : 0.18) }
                GradientStop { position: 1; color: "transparent" }
            }
        }
    }
    // In the top bar's row: the top bar itself, as the shell draws it (TopBar.qml)
    Glass { visible: bar.joined; anchors.fill: parent; kind: "bar"; shadow: false }
    Rectangle { visible: bar.joined; anchors.bottom: parent.bottom; width: parent.width; height: 1; color: bar.t.barBorder }
    Item {
        anchors.fill: parent
        clip: true
        visible: !bar.joined && !(bar.clear && bar.t.titleClear && !bar.fullScreen)
        Rectangle {
            width: parent.width; height: parent.height + bar.radius
            radius: bar.fullScreen ? 0 : bar.radius
            gradient: Gradient {
                GradientStop { position: 0; color: bar.t.toolGrad.length === 2 ? bar.t.toolGrad[0] : bar.t.toolBg }
                GradientStop { position: 1; color: bar.t.toolGrad.length === 2 ? bar.t.toolGrad[1] : bar.t.toolBg }
            }
        }
    }
    Rectangle { visible: !bar.joined && !(bar.clear && bar.t.titleClear && !bar.fullScreen); anchors.bottom: parent.bottom; width: parent.width; height: 1; color: bar.t.toolBorder }

    // Empty space moves the window; a double click maximizes it. One move per
    // press, and none after a double click: maximizing moves the window under
    // the pointer while the button is still down, so the pointer's place in the
    // bar jumped by hundreds of pixels, which started a move - sometimes sent
    // after the button was already up, leaving the window stuck to the pointer
    // (11 Dec 2026). Up in the top bar's row the same: a drag takes the window
    // down out of it, a double click restores it.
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
        x: bar.buttonsRight ? row.width - 12 - bar.edgeR - width : 12 + bar.edgeL; anchors.verticalCenter: parent.verticalCenter
        reversed: bar.buttonsRight
        active: bar.active
        maximized: bar.maximized
        onCloseClicked: bar.closeClicked()
        onMinimizeClicked: bar.minimizeClicked()
        onMaximizeClicked: bar.maximizeClicked()
    }

    MenuButton {
        id: menuButton
        // (the app's menus on the top bar stand for it in the bar's row)
        visible: bar.commands !== null && !(bar.joined && BarRoom.barMenus)
        commands: bar.commands
        ink: bar.joined ? bar.t.barText : bar.t.toolText
        x: bar.buttonsRight ? row.width - 24 - bar.edgeR - buttons.width - width : 24 + bar.edgeL + buttons.width
        anchors.verticalCenter: parent.verticalCenter
    }

    Row {
        id: leadingSlot
        x: bar.buttonsRight ? row.width - 24 - bar.edgeR - buttons.width - bar.menuRoom - width : 24 + bar.edgeL + buttons.width + bar.menuRoom
        anchors.verticalCenter: parent.verticalCenter
        layoutDirection: bar.buttonsRight ? Qt.RightToLeft : Qt.LeftToRight
        spacing: 6
    }


    Stripes {
        visible: !bar.joined && !bar.hasMiddle
        anchors.left: parent.left; anchors.leftMargin: 12 + bar.edgeL + (bar.uneven ? (bar.buttonsRight ? bar.trailingSide : bar.buttonsSide) : bar.sideWidth) + 16
        anchors.right: titleText.left; anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        height: 11
    }
    // The title's full width, measured apart: an elided Text's own implicitWidth
    // can follow its width, which loops in narrow windows.
    TextMetrics { id: titleMetrics; text: bar.title; font: titleText.font }
    Text {
        id: titleText
        visible: !bar.hasMiddle && bar.titleFits
        anchors.verticalCenter: parent.verticalCenter
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.horizontalCenterOffset: bar.titleShift + (bar.edgeL - bar.edgeR) / 2
        width: Math.max(0, Math.min(Math.ceil(titleMetrics.advanceWidth) + leftPadding + rightPadding + 1, bar.titleRoom))
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideMiddle
        text: bar.title
        color: bar.ink
        opacity: bar.active ? 1 : 0.6
        font.family: bar.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        // In the striped themes the title sits on a plain band
        leftPadding: bar.t.stripeA !== "" && !bar.joined ? 8 : 0
        rightPadding: leftPadding
        Rectangle { z: -1; anchors.fill: parent; visible: bar.t.stripeA !== "" && !bar.joined; color: bar.t.toolBg }
    }
    Stripes {
        visible: !bar.joined && !bar.hasMiddle
        anchors.left: titleText.right; anchors.leftMargin: 8
        anchors.right: parent.right; anchors.rightMargin: 12 + bar.edgeR + (bar.uneven ? (bar.buttonsRight ? bar.buttonsSide : bar.trailingSide) : bar.sideWidth) + 16
        anchors.verticalCenter: parent.verticalCenter
        height: 11
    }
    // An app's own middle (Files' path and search, Notes' menus): from after
    // the window's pieces to before the trailing slot
    Item {
        id: middleSlot
        x: bar.buttonsRight ? 12 + bar.edgeL + bar.trailingSide + 12 : 12 + bar.edgeL + bar.buttonsSide + 12
        width: Math.max(0, row.width - bar.edgeL - bar.edgeR - 24 - bar.buttonsSide - bar.trailingSide - 24)
        height: parent.height
    }

    Item {
        id: trailingSlot
        anchors.right: bar.buttonsRight ? undefined : parent.right; anchors.rightMargin: 12 + bar.chipRoom + bar.edgeR
        anchors.left: bar.buttonsRight ? parent.left : undefined; anchors.leftMargin: 12 + bar.chipRoom + bar.edgeL
        anchors.top: parent.top; anchors.bottom: parent.bottom
        width: childrenRect.width
    }
    }

    readonly property real menuRoom: menuButton.visible ? menuButton.width + 6 : 0
    Shortcut {
        sequence: "F10"
        enabled: bar.commands !== null && bar.commands.menuKey
        onActivated: bar.commands.toggle(menuButton, true)
    }
    // Full screen and back (where the app has no full screen of its own:
    // Pictures, Video and a box's screen keep theirs). The same key as
    // Window › Enter Full Screen: F11, or Terminal's own from Settings › Keys
    Shortcut {
        sequence: bar.commands ? bar.commands.fullKey : "F11"
        enabled: !!bar.win && !bar.ownFull && sequence !== ""
        onActivated: BarRoom.toggleFullScreen(bar.win)
    }

    // The room between the top bar's ends (all of it in its own row). (On the
    // title bar itself, not in the row that slides in full screen: `bar.` reads them.)
    readonly property real inner: row.width - edgeL - edgeR
    // In the bar's row a title has the room between the window's pieces, all of
    // it (the middle slot's): in the middle of the row when it fits there, else as
    // near as it goes; never over the buttons or the bar's items, and none at all
    // when the room is less than a short word (the bar plans room for it: TopBar.qml)
    readonly property real roomLo: middleSlot.x
    readonly property real roomHi: middleSlot.x + middleSlot.width
    readonly property bool titleFits: !joined || roomHi - roomLo >= 40
    // Where a title of width w goes (Whiteboard's own title uses it too)
    function titleX(w) {
        const mid = edgeL + inner / 2
        return joined ? Math.max(roomLo, Math.min(roomHi - w, mid - w / 2)) : (row.width - w) / 2
    }
    readonly property real titleRoom: joined ? roomHi - roomLo
                                      : uneven ? bar.inner - 2 * (12 + 24) - buttonsSide - trailingSide
                                      : bar.inner - 2 * (12 + sideWidth + 40)
    readonly property real titleShift: {
        if (joined) return titleX(titleText.width) + titleText.width / 2 - (edgeL + inner / 2)
        if (!uneven) return 0
        const over = titleText.width / 2 + 12 + 24 + trailingSide - bar.inner / 2
        return buttonsRight ? Math.max(0, over) : Math.min(0, -over)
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
}
