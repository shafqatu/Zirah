import QtQuick
import Zirah.Ui

// The title bar of a Zirah app window: one row (0.9.7, "menus in a slim
// window row"; 32 points since 0.9.8), as high as the row of the frames Zirah
// draws for other apps (SLIM_ROW in src/decoration): the window buttons, the window's menus as
// words (File Edit View …, then Window and Help: its list, CommandList.qml),
// and the title, in the middle when it fits there (between pinstripes in the
// classic themes), with an optional slot at the end. A word drops its menu
// under it. When the window is too narrow for the words they fold into the
// menu button, and the title shortens, then goes: nothing is drawn over
// anything. F10 opens the whole card (its search and every menu).
//
// On a desktop read from the right (Urdu, Pashto) the buttons are on the
// right: turned round with the window in an app that speaks the language,
// put there in one that doesn't yet (src/language).
//
// In a window opened just this once the compositor draws its chip over the end
// of the bar (src/decoration, deco-once.cpp), so nothing inside can leave it
// out. The app's own pieces stand before it, and the title keeps clear of it.
//
// In full screen it goes, and comes over the page while the pointer is at the
// top edge. A right click on it opens the window's menu there (the shell's
// Window card: Pin on Top and Arrange's little screens, as for every window).
// Resting on the maximize button opens the desktop's Arrange card under it
// (WindowButtons.qml).
Item {
    id: bar
    property string title: ""
    property bool active: true
    property bool maximized: false
    property real radius: 0                 // top corners, 0 when maximized
    property bool windowButtons: true       // false: the window has its system's own (the Mac Whiteboard)
    // (once for a title that moved over beside a long end; every title does now)
    property bool titleSlides: false
    default property alias trailing: trailingSlot.data
    // Beside the menus: an app's back button (Control Panel). A Row, so a
    // hidden one takes no room.
    property alias leading: leadingSlot.data
    // In place of the title: an app's own (Files' path and tools). The title
    // is still the window's name for the switcher.
    property alias middle: middleSlot.data
    // (one that's hidden for now gives the title back: Files side by side)
    readonly property bool hasMiddle: middleSlot.visibleChildren.length > 0
    // The window's commands (CommandList.qml): its menus as words, or the menu
    // button when they don't fit; F10 opens its card
    property CommandList commands: null
    // The menus as words in the row; false keeps them in the menu button (an
    // app whose middle needs the row: Files' toolbar does by itself)
    property bool menuWords: true
    signal closeClicked()
    signal minimizeClicked()
    signal maximizeClicked()
    signal dragStarted()                    // start a system move
    readonly property var t: Theme.t
    readonly property bool buttonsRight: Say.desktopRightToLeft && !Say.rightToLeft

    // ---- the window it's in: full screen or not ----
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

    // The window's one row, every look's: 32, with 26-point buttons and tools
    // (0.9.8: a little more header, paid by a slimmer footer, Theme.footerHeight);
    // an app with another row says so (the Mac Whiteboard's, beside the Mac's own
    // buttons). The frames Zirah draws for other apps are as high (SLIM_ROW).
    property real normalHeight: 32
    readonly property real rowHeight: normalHeight
    // What fits in it: the menu words, and the buttons apps put in its slots
    readonly property real controlHeight: rowHeight - 6
    height: fullScreen ? 0 : rowHeight
    z: fullScreen ? 50 : 0
    // What's written and drawn on it
    readonly property color ink: clear && t.titleClear ? t.winText : t.toolText
    readonly property color inkMuted: clear && t.titleClear ? t.winMuted : t.toolMuted
    // Words written straight on Glass's clear pane get a halo, so they read
    // over any wallpaper (Theme's titleHalo; none in the other looks)
    readonly property bool halo: clear && t.titleClear && Qt.color(t.titleHalo).a > 0

    // Background, rounded at the top only. Over a WindowBackdrop in the glassy
    // themes the bar is the backdrop itself (titleClear), as in USB Maker.
    property bool clear: false

    // ---- the menus as words: the app's own, then Window and Help ----
    readonly property var menuList: {
        if (!commands) return []
        const out = []
        for (const m of commands.menus) {
            if (!m || m.id === "window" || m.id === "help") continue
            out.push({ id: m.id, title: m.title || commands.stdMenu(m.id).title })
        }
        out.push({ id: "window", title: commands.stdMenu("window").title },
                 { id: "help", title: commands.stdMenu("help").title })
        return out
    }
    FontMetrics { id: wordMetrics; font.family: bar.t.font; font.pixelSize: Theme.fs(13) }
    readonly property real wordPad: 7
    // Their width all together, measured apart (never by what's shown, which follows the choice)
    readonly property real wordsWidth: {
        wordMetrics.font   // (advanceWidth() is a call: this makes the width follow the text size)
        let w = 0
        for (const m of menuList) w += Math.ceil(wordMetrics.advanceWidth(m.title)) + 2 * wordPad
        return w
    }
    // Words while they fit beside a short title (the start of a long one), else the menu button
    readonly property real titleKeep: title === "" ? 0 : Math.min(120, Math.ceil(titleMetrics.advanceWidth))
    readonly property bool wordsShown: menuWords && commands !== null && !hasMiddle && menuList.length > 0
        && wordsWidth <= row.width - 12 - buttonsW - 10 - (leadingSlot.width > 0 ? leadingSlot.width + 8 : 0)
                         - endSide - 24 - titleKeep
    // The menu open under its word (CommandList.drop), "" for none
    readonly property string openMenu: commands && commands.shown ? commands.dropped : ""
    // A menu by its id, from a key (Notes' Alt+F …): dropped from its word, or
    // the card at that menu when the words are folded
    function showMenu(id) {
        if (!commands) return
        const i = menuList.findIndex(m => m.id === id)
        const word = wordsShown && i >= 0 ? wordRepeater.itemAt(i) : null
        if (word) commands.drop(word, id, true)
        else commands.open(menuButton, true, id)
    }
    function dropMenu(id, under, fromKeyboard) {
        if (!commands) return
        if (openMenu === id) { commands.close(); return }
        commands.drop(under, id, fromKeyboard === true)
    }
    // Left and Right in a dropped menu: the word beside it, as the row reads
    Connections {
        target: bar.commands
        function onSidewaysAsked(step) {
            const i = bar.menuList.findIndex(m => m.id === bar.openMenu)
            if (i < 0 || !bar.wordsShown) return
            const n = bar.menuList.length
            const next = (i + (bar.buttonsRight ? -step : step) + n) % n
            const word = wordRepeater.itemAt(next)
            if (word) bar.commands.drop(word, bar.menuList[next].id, true)
        }
        // Window › Arrange…: the desktop's card, under the maximize button
        function onArrangeAsked() { if (bar.windowButtons) buttons.askArrange(true) }
    }

    // ---- what each side takes, for the title and the middle between them ----
    readonly property real buttonsW: windowButtons ? buttons.width : 0
    readonly property real leadSide: 12 + buttonsW + (wordsShown ? 10 + wordRow.width : 0)
                                     + (menuButton.visible ? 10 + menuButton.width : 0)
                                     + (leadingSlot.width > 0 ? 8 + leadingSlot.width : 0)
    readonly property real endSide: 12 + chipRoom + trailingSlot.childrenRect.width
    readonly property real roomLo: (buttonsRight ? endSide : leadSide) + 12
    readonly property real roomHi: row.width - (buttonsRight ? leadSide : endSide) - 12
    // A title has the room between the two sides, all of it: in the middle of the
    // row when it fits there, else as near as it goes; none under a short word's width
    readonly property real titleRoom: Math.max(0, roomHi - roomLo - (t.stripeA !== "" ? 24 : 0))
    readonly property bool titleFits: titleRoom >= 40
    // Where a title of width w goes (Whiteboard's own title uses it too)
    function titleX(w) { return Math.max(roomLo, Math.min(roomHi - w, (row.width - w) / 2)) }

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
        Item {
            anchors.fill: parent
            clip: true
            visible: !(bar.clear && bar.t.titleClear && !bar.fullScreen)
            Rectangle {
                width: parent.width; height: parent.height + bar.radius
                radius: bar.fullScreen ? 0 : bar.radius
                gradient: Gradient {
                    GradientStop { position: 0; color: bar.t.toolGrad.length === 2 ? bar.t.toolGrad[0] : bar.t.toolBg }
                    GradientStop { position: 1; color: bar.t.toolGrad.length === 2 ? bar.t.toolGrad[1] : bar.t.toolBg }
                }
            }
        }
        Rectangle { visible: !(bar.clear && bar.t.titleClear && !bar.fullScreen); anchors.bottom: parent.bottom; width: parent.width; height: 1; color: bar.t.toolBorder }

        // Empty space moves the window; a double click maximizes it. One move per
        // press, and none after a double click: maximizing moves the window under
        // the pointer while the button is still down, so the pointer's place in the
        // bar jumped by hundreds of pixels, which started a move - sometimes sent
        // after the button was already up, leaving the window stuck to the pointer
        // (11 Dec 2026). A right click drops the Window menu where it was.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            property point pressAt
            property bool canDrag: false
            onPressed: (e) => {
                if (e.button === Qt.RightButton) {
                    // The shell's Window card, as every window has (x as the screen shows it:
                    // a turned window is mirrored); the window's own Window menu when the
                    // shell can't be asked
                    if (!CommandHub.windowMenu(bar.win, Say.rightToLeft ? row.width - e.x : e.x) && bar.commands) {
                        spot.x = e.x; bar.commands.drop(spot, "window", false)
                    }
                    return
                }
                pressAt = Qt.point(e.x, e.y); canDrag = true
            }
            onReleased: canDrag = false
            onCanceled: canDrag = false
            onPositionChanged: (e) => {
                if (pressed && canDrag && (Math.abs(e.x - pressAt.x) > 3 || Math.abs(e.y - pressAt.y) > 3)) {
                    canDrag = false
                    bar.dragStarted()
                }
            }
            onDoubleClicked: (e) => { if (e.button === Qt.LeftButton) { canDrag = false; bar.maximizeClicked() } }
        }
        // (where a right click drops the menu from: the row's height, under the pointer)
        Item { id: spot; width: 1; height: bar.rowHeight }

        WindowButtons {
            id: buttons
            visible: bar.windowButtons
            x: bar.buttonsRight ? row.width - 12 - width : 12
            anchors.verticalCenter: parent.verticalCenter
            reversed: bar.buttonsRight
            active: bar.active
            maximized: bar.maximized
            // (never with the window's own menu open, nor in full screen)
            arrange: !(bar.commands && bar.commands.shown) && !bar.fullScreen
            onCloseClicked: bar.closeClicked()
            onMinimizeClicked: bar.minimizeClicked()
            onMaximizeClicked: bar.maximizeClicked()
        }

        // The menus as words, after the buttons
        Row {
            id: wordRow
            visible: bar.wordsShown
            x: bar.buttonsRight ? row.width - 12 - bar.buttonsW - 10 - width : 12 + bar.buttonsW + 10
            anchors.verticalCenter: parent.verticalCenter
            layoutDirection: bar.buttonsRight ? Qt.RightToLeft : Qt.LeftToRight
            Accessible.role: Accessible.MenuBar
            Repeater {
                id: wordRepeater
                model: bar.wordsShown ? bar.menuList : []
                delegate: MenuWord {}
            }
        }

        // …or, when they don't fit, the menu button
        MenuButton {
            id: menuButton
            visible: bar.commands !== null && !bar.wordsShown
            commands: bar.commands
            ink: bar.ink
            x: bar.buttonsRight ? row.width - 12 - bar.buttonsW - 10 - width : 12 + bar.buttonsW + 10
            anchors.verticalCenter: parent.verticalCenter
        }

        Row {
            id: leadingSlot
            readonly property real after: 12 + bar.buttonsW + (bar.wordsShown ? 10 + wordRow.width : 0)
                                          + (menuButton.visible ? 10 + menuButton.width : 0) + 8
            x: bar.buttonsRight ? row.width - after - width : after
            anchors.verticalCenter: parent.verticalCenter
            layoutDirection: bar.buttonsRight ? Qt.RightToLeft : Qt.LeftToRight
            spacing: 6
        }

        Stripes {
            visible: !bar.hasMiddle && bar.titleFits && width >= 6
            x: bar.roomLo; width: titleText.x - 8 - x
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
            width: Math.max(0, Math.min(Math.ceil(titleMetrics.advanceWidth) + leftPadding + rightPadding + 1, bar.titleRoom))
            x: bar.titleX(width)
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideMiddle
            text: bar.title
            color: bar.ink
            style: bar.halo ? Text.Outline : Text.Normal
            styleColor: bar.t.titleHalo
            opacity: bar.active ? 1 : 0.6
            font.family: bar.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            // In the striped themes the title sits on a plain band
            leftPadding: bar.t.stripeA !== "" ? 8 : 0
            rightPadding: leftPadding
            Rectangle { z: -1; anchors.fill: parent; visible: bar.t.stripeA !== ""; color: bar.t.toolBg }
        }
        Stripes {
            visible: !bar.hasMiddle && bar.titleFits && width >= 6
            x: titleText.x + titleText.width + 8; width: bar.roomHi - x
            anchors.verticalCenter: parent.verticalCenter
            height: 11
        }
        // An app's own middle (Files' path and tools): the room between the two sides
        Item {
            id: middleSlot
            x: bar.roomLo
            width: Math.max(0, bar.roomHi - bar.roomLo)
            height: parent.height
        }

        Item {
            id: trailingSlot
            anchors.right: bar.buttonsRight ? undefined : parent.right; anchors.rightMargin: 12 + bar.chipRoom
            anchors.left: bar.buttonsRight ? parent.left : undefined; anchors.leftMargin: 12 + bar.chipRoom
            anchors.top: parent.top; anchors.bottom: parent.bottom
            width: childrenRect.width
        }
    }

    // One menu's word: its menu drops under it; while one is open, the pointer
    // moving onto another opens that one instead
    component MenuWord: Rectangle {
        id: word
        required property var modelData
        required property int index
        readonly property bool lit: bar.openMenu === modelData.id
        readonly property bool mono: bar.t.style === "mono"
        width: { wordMetrics.font; return Math.ceil(wordMetrics.advanceWidth(modelData.title)) + 2 * bar.wordPad }   // (follows the text size)
        height: bar.controlHeight
        radius: bar.t.appRadius > 0 ? 5 : 0
        color: lit ? (mono ? bar.t.toolText : Qt.alpha(bar.ink, 0.16))
                   : wordMouse.containsMouse ? Qt.alpha(bar.ink, mono ? 0.12 : 0.10) : "transparent"
        Accessible.role: Accessible.MenuItem
        Accessible.name: modelData.title
        Text {
            anchors.centerIn: parent
            text: word.modelData.title
            color: word.lit && word.mono ? bar.t.toolBg : bar.ink
            style: bar.halo ? Text.Outline : Text.Normal
            styleColor: bar.t.titleHalo
            opacity: bar.active ? 1 : 0.7
            font: wordMetrics.font
        }
        MouseArea {
            id: wordMouse
            anchors.fill: parent
            hoverEnabled: true
            onPressed: bar.dropMenu(word.modelData.id, word, false)
            onEntered: if (bar.openMenu !== "" && !word.lit) bar.commands.drop(word, word.modelData.id, false)
        }
    }

    Shortcut {
        sequence: "F10"
        enabled: bar.commands !== null && bar.commands.menuKey
        onActivated: bar.commands.toggle(bar.wordsShown ? wordRow : menuButton, true)
    }
    // Full screen and back (where the app has no full screen of its own:
    // Pictures, Video and a box's screen keep theirs). The same key as
    // Window › Enter Full Screen: F11, or Terminal's own from Settings › Keys
    Shortcut {
        sequence: bar.commands ? bar.commands.fullKey : "F11"
        enabled: !!bar.win && !bar.ownFull && sequence !== ""
        onActivated: FullScreen.toggle(bar.win)
    }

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
}
