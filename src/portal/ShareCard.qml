import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Portal

// "Meetly wants to see your screen" (the canvas board "Screenshot &
// Recording" › App asks), or "Meetly wants a screenshot", or one of
// xdg-desktop-portal's own yes/no questions ("Allow Meetly to Use the
// Camera?", in its words, with its extra choices). The screen dimmed
// below the top bar, the card in the theme's menu colours: what to share as
// pictures to pick from, the note that protected windows are never offered,
// Next time, and Don't allow / Share. Enter shares, Esc says no, the arrow
// keys move between pictures and Tab between A window and The whole screen.
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    width: Screen.width
    height: Screen.height
    title: shot ? qsTr("Screenshot") : qsTr("Screen sharing")

    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }
    Binding { target: Theme; property: "wallpaper"; value: (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme) }

    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool glass: t.style === "glass" && t.dark === true   // the dark glass: Glass Midnight (Glass was charcoal by day until 0.9.13)
    readonly property bool square: t.popRadius === 0
    readonly property bool shot: Ask.kind === "screenshot"
    readonly property bool access: Ask.kind === "access"
    readonly property string appName: Ask.appName !== "" ? Ask.appName : qsTr("An app")
    // The board's colours for the picked picture and the card's lines
    readonly property color hi: t.accent
    // Mono marks the picked one by its outline alone (white on white in Mono Inverted otherwise)
    readonly property color pickedBg: mono ? "transparent"
                                    : t.dark ? Qt.rgba(1, 1, 1, 0.12)
                                    : Qt.rgba(Qt.color(t.accent).r, Qt.color(t.accent).g, Qt.color(t.accent).b, 0.07)
    readonly property color popLine: glass ? Qt.rgba(1, 1, 1, 0.22) : t.divider

    // What is picked, per tab, so switching back keeps it
    property string tab: "window"
    property string pickedWindow: ""
    property string pickedScreen: ""
    property string nextTime: Ask.rule
    property bool sound: false
    readonly property var items: tab === "window" ? Ask.windows : Ask.screens
    readonly property string picked: tab === "window" ? pickedWindow : pickedScreen
    readonly property bool canShare: shot || access || items.some(i => i.key === picked)
    // Access questions' extra choices, id → value ("true"/"false" for a box)
    property var choiceValues: ({})

    Component.onCompleted: {
        const pre = Ask.preselect
        tab = !Ask.offerWindows || pre.startsWith("screen:") ? "screen" : "window"
        pickedWindow = pre.startsWith("window:") ? pre : ""
        pickedScreen = pre.startsWith("screen:") ? pre : (Ask.screens.length > 0 ? Ask.screens[0].key : "")
        const values = {}
        for (const c of Ask.choices) values[c.id] = c.initial
        choiceValues = values
    }
    function setChoice(id, value) {
        const values = Object.assign({}, choiceValues)
        values[id] = value
        choiceValues = values
    }
    // A line drawing for the frontend's (symbolic) icon name
    function accessGlyph(name) {
        if (name.indexOf("camera") >= 0) return "M3 7h12v10H3z M15 10.5l6-3v9l-6-3"
        if (name.indexOf("location") >= 0) return "M12 21s-7-6.2-7-11a7 7 0 0 1 14 0c0 4.8-7 11-7 11z M12 7.5a2.5 2.5 0 1 0 0 5a2.5 2.5 0 0 0 0-5z"
        if (name.indexOf("screenshot") >= 0 || name.indexOf("screenshooter") >= 0) return "M4 7h3l2-3h6l2 3h3v12H4z M12 10a3.5 3.5 0 1 0 0 7a3.5 3.5 0 0 0 0-7z"
        return "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z"
    }

    // The menu's own card asks for focus too: the card takes it whenever the window comes up
    onVisibleChanged: if (visible) Qt.callLater(() => card.forceActiveFocus())
    onActiveChanged: if (active && !menu.visible) card.forceActiveFocus()

    function pick(key) {
        if (tab === "window") pickedWindow = key
        else pickedScreen = key
    }
    function move(step) {
        if (shot || items.length === 0) return
        const at = items.findIndex(i => i.key === picked)
        const next = at < 0 ? 0 : Math.max(0, Math.min(items.length - 1, at + step))
        pick(items[next].key)
        tiles.positionViewAtIndex(next, GridView.Contain)
    }
    function share() {
        if (!canShare) return
        if (access) Ask.answerChoices(true, choiceValues)
        else Ask.answer(true, shot ? "" : picked, nextTime, sound)
    }
    function deny() {
        if (access) Ask.answerChoices(false, {})
        else Ask.answer(false, "", nextTime, false)
    }

    Repainter { id: repaint }
    Connections { target: Ask; function onThumbsChanged() { repaint.kick() } }

    // Snapshots and demos draw the desktop behind; for real the compositor shows it.
    Wallpaper { anchors.fill: parent; visible: Ask.demo }
    Rectangle { anchors.fill: parent; color: win.t.ovBg }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }   // modal

    Glass {
        id: card
        kind: "menu"
        width: Math.min(700, win.width - 32)
        height: col.implicitHeight + 44
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(16, Math.round((win.height - height) / 3))
        focus: true
        Accessible.role: Accessible.Dialog
        Accessible.name: title.text
        Keys.onEscapePressed: win.deny()
        Keys.onReturnPressed: win.share()
        Keys.onEnterPressed: win.share()
        Keys.onLeftPressed: win.move(-1)
        Keys.onRightPressed: win.move(1)
        Keys.onUpPressed: win.move(-3)
        Keys.onDownPressed: win.move(3)
        Keys.onTabPressed: if (tabs.visible) win.tab = win.tab === "window" ? "screen" : "window"
        Keys.onBacktabPressed: if (tabs.visible) win.tab = win.tab === "window" ? "screen" : "window"

        Column {
            id: col
            x: 22; y: 22
            width: parent.width - 44
            spacing: 16

            // Who asks, and what for
            Row {
                width: parent.width
                spacing: 14
                Item {
                    width: 52; height: 52
                    readonly property bool known: Ask.appId !== "" || Ask.appIcon !== ""
                    AppIcon { visible: parent.known; anchors.fill: parent; size: 52; appId: Ask.appId; icon: Ask.appIcon }
                    // No icon to show: the board's tile, a camera (or a picture for screenshots)
                    Rectangle {
                        visible: !parent.known
                        anchors.fill: parent
                        radius: win.square ? 0 : 12
                        border.width: win.mono ? 2 : 0
                        border.color: "#000000"
                        gradient: Gradient {
                            GradientStop { position: 0; color: win.mono ? "#FFFFFF" : "#38BDF8" }
                            GradientStop { position: 1; color: win.mono ? "#FFFFFF" : "#2563EB" }
                        }
                        PathIcon {
                            anchors.centerIn: parent
                            size: 28; lineWidth: 2
                            color: win.mono ? "#000000" : "#FFFFFF"
                            path: win.access ? win.accessGlyph(Ask.accessIcon)
                                  : win.shot ? "M4 7h3l2-3h6l2 3h3v12H4z M12 10a3.5 3.5 0 1 0 0 7a3.5 3.5 0 0 0 0-7z"
                                  : "M3 7h12v10H3z M15 10.5l6-3v9l-6-3"
                        }
                    }
                }
                Column {
                    width: parent.width - 66
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4
                    Text {
                        id: title
                        width: parent.width; wrapMode: Text.Wrap
                        text: win.access ? Ask.title
                              : win.shot ? qsTr("%1 wants a screenshot").arg(win.appName) : qsTr("%1 wants to see your screen").arg(win.appName)
                        color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        visible: text !== ""
                        text: win.access ? Ask.subtitle
                              : win.shot ? qsTr("It gets one picture of the whole screen.")
                              : qsTr("It sees only what you pick. Stop sharing from the top bar at any time.")
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }

            // A window | The whole screen
            Rectangle {
                id: tabs
                visible: !win.shot && !win.access && Ask.offerWindows && Ask.offerScreens
                width: tabRow.implicitWidth + 4; height: 32
                radius: win.square ? 0 : 7
                color: win.t.segBg
                border.width: win.t.segBorder === "transparent" ? 0 : 1
                border.color: win.t.segBorder
                Accessible.role: Accessible.PageTabList
                Accessible.name: qsTr("What to share")
                Row {
                    id: tabRow
                    x: 2; y: 2
                    spacing: 2
                    Repeater {
                        model: [{ id: "window", label: qsTr("A window") }, { id: "screen", label: qsTr("The whole screen") }]
                        delegate: Item {
                            id: tabItem
                            required property var modelData
                            readonly property bool on: win.tab === modelData.id
                            width: tabLabel.implicitWidth + 32; height: 28
                            Accessible.role: Accessible.PageTab
                            Accessible.name: modelData.label
                            Accessible.checked: on
                            // The board's soft shadow under the picked one, in the modern themes
                            Rectangle {
                                visible: tabItem.on && !win.t.bevel && !win.mono
                                anchors.fill: parent; anchors.topMargin: 1; anchors.bottomMargin: -1
                                radius: win.square ? 0 : 7
                                color: Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.16)
                            }
                            Rectangle {
                                anchors.fill: parent
                                radius: win.square ? 0 : 7
                                color: tabItem.on ? win.t.segSelBg : (tabMouse.containsMouse ? win.t.hover : "transparent")
                                border.width: tabItem.on && win.t.bevel ? 1 : 0
                                border.color: win.t.segBorder
                            }
                            Text {
                                id: tabLabel
                                anchors.centerIn: parent
                                text: tabItem.modelData.label
                                color: tabItem.on ? win.t.segSelText : win.t.segText
                                font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
                            }
                            MouseArea {
                                id: tabMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: win.tab = tabItem.modelData.id
                            }
                        }
                    }
                }
            }

            // The pictures to pick from: three to a row, two rows before it scrolls
            Item {
                visible: !win.access
                width: parent.width
                height: win.items.length === 0 ? 60 : Math.min(tiles.contentHeight, 2 * tiles.cellHeight)
                GridView {
                    id: tiles
                    // Each cell carries 14 px of room on its right; the last column's sticks out
                    anchors.fill: parent
                    anchors.rightMargin: -14
                    clip: true
                    interactive: contentHeight > height
                    boundsBehavior: Flickable.StopAtBounds
                    cellWidth: Math.floor(width / 3)
                    cellHeight: 170
                    model: win.items
                    Accessible.role: Accessible.List
                    Accessible.name: win.tab === "window" ? qsTr("Windows") : qsTr("Screens")
                    delegate: Item {
                        id: tile
                        required property var modelData
                        required property int index
                        readonly property bool on: !win.shot && win.picked === modelData.key
                        readonly property bool isWindow: modelData.key.startsWith("window:")
                        width: tiles.cellWidth - 14
                        height: tiles.cellHeight - 14
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.title
                        Accessible.checked: on

                        Rectangle {
                            anchors.fill: parent
                            radius: win.square ? 0 : 10
                            color: tile.on ? win.pickedBg : (tileMouse.containsMouse && !win.shot ? win.t.hover : "transparent")
                            border.width: 2
                            border.color: tile.on ? win.hi : "transparent"
                        }
                        Rectangle {
                            id: thumbBox
                            x: 8; y: 8
                            width: parent.width - 16; height: 112
                            radius: win.square ? 0 : 3
                            color: win.t.wall
                            clip: true
                            Image {
                                id: thumb
                                anchors.fill: parent
                                // A window sits on the desktop colour with a little room; a screen fills it
                                anchors.margins: tile.isWindow ? 8 : 0
                                fillMode: tile.isWindow ? Image.PreserveAspectFit : Image.PreserveAspectCrop
                                source: "image://portalthumb/" + tile.modelData.key + "?" + Ask.thumbs
                                cache: false
                                smooth: true
                                mipmap: true
                            }
                            // Until (or unless) its picture comes: the app's icon or a screen
                            AppIcon {
                                visible: tile.isWindow && thumb.status !== Image.Ready
                                anchors.centerIn: parent
                                size: 40
                                appId: tile.modelData.appId || ""
                                icon: tile.modelData.icon || ""
                            }
                            PathIcon {
                                visible: !tile.isWindow && thumb.status !== Image.Ready
                                anchors.centerIn: parent
                                size: 36; lineWidth: 1.8
                                color: win.t.muted
                                path: "M3 4h18v12H3z M8 20h8 M12 16v4"
                            }
                        }
                        Row {
                            x: 8
                            anchors.top: thumbBox.bottom; anchors.topMargin: 8
                            width: parent.width - 16
                            spacing: 8
                            Item {
                                width: 20; height: 20
                                AppIcon { visible: tile.isWindow; anchors.fill: parent; size: 20; appId: tile.modelData.appId || ""; icon: tile.modelData.icon || "" }
                                PathIcon { visible: !tile.isWindow; anchors.centerIn: parent; size: 18; lineWidth: 2; color: win.t.text; path: "M3 4h18v12H3z M8 20h8 M12 16v4" }
                            }
                            Text {
                                width: parent.width - 28
                                anchors.verticalCenter: parent.verticalCenter
                                text: tile.modelData.detail ? tile.modelData.title + " · " + tile.modelData.detail : tile.modelData.title
                                elide: Text.ElideRight
                                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
                            }
                        }
                        // The tick on the picked one
                        Rectangle {
                            visible: tile.on
                            anchors.right: parent.right; anchors.rightMargin: 14
                            y: 14
                            width: 22; height: 22; radius: win.square ? 0 : 11
                            color: win.hi
                            PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 3.2; color: win.mono ? win.t.popSolid : "#FFFFFF"; path: "M5 12l5 5 9-10" }
                        }
                        MouseArea {
                            id: tileMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: !win.shot
                            onClicked: win.pick(tile.modelData.key)
                            onDoubleClicked: { win.pick(tile.modelData.key); win.share() }
                        }
                    }
                }
                ScrollBar { flickable: tiles; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom }
                Text {
                    visible: win.items.length === 0
                    anchors.centerIn: parent
                    text: win.tab === "window" ? qsTr("No windows are open.") : qsTr("No screen to share.")
                    color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                }
            }

            // An Access question's own text and extra choices
            Text {
                visible: win.access && Ask.body !== ""
                width: parent.width
                wrapMode: Text.Wrap
                text: Ask.body
                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            Repeater {
                model: win.access ? Ask.choices : []
                delegate: Item {
                    id: choice
                    required property var modelData
                    readonly property bool box: modelData.options.length === 0
                    readonly property var value: win.choiceValues[modelData.id]
                    width: col.width; height: 30
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 200
                        elide: Text.ElideRight
                        text: choice.modelData.label
                        color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                    }
                    FSwitch {
                        visible: choice.box
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        checked: choice.value === "true"
                        Accessible.name: choice.modelData.label
                        onToggled: (on) => win.setChoice(choice.modelData.id, on ? "true" : "false")
                    }
                    Item {
                        id: optionButton
                        visible: !choice.box
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        width: 190; height: 30
                        readonly property var current: choice.modelData.options.find(o => o.id === choice.value)
                        Accessible.role: Accessible.ComboBox
                        Accessible.name: choice.modelData.label
                        Rectangle {
                            anchors.fill: parent
                            radius: win.square ? 0 : 6
                            border.width: 1; border.color: win.t.sBorder
                            gradient: Gradient {
                                GradientStop { position: 0; color: win.t.sBg }
                                GradientStop { position: 1; color: win.t.sBg2 }
                            }
                        }
                        Text {
                            x: 10; width: parent.width - 34
                            anchors.verticalCenter: parent.verticalCenter
                            elide: Text.ElideRight
                            text: optionButton.current ? optionButton.current.label : ""
                            color: win.t.sText; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                        PathIcon {
                            anchors.right: parent.right; anchors.rightMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            size: 12; lineWidth: 2.6; path: "M6 9l6 6l6-6"; color: win.t.sText
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                const p = optionButton.mapToItem(menu, 0, optionButton.height + 2)
                                menu.menuWidth = optionButton.width
                                menu.openAt(p.x, p.y, choice.modelData.options.map(o => ({
                                    id: "choice\n" + choice.modelData.id + "\n" + o.id, label: o.label, checked: o.id === choice.value
                                })), false)
                            }
                        }
                    }
                }
            }

            // Protected windows
            Row {
                visible: !win.access
                width: parent.width
                spacing: 8
                PathIcon { size: 15; lineWidth: 2.2; color: win.t.muted; path: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3"; y: 1 }
                Text {
                    width: parent.width - 23
                    wrapMode: Text.Wrap
                    lineHeight: 1.15
                    text: win.shot ? qsTr("Passwords, password prompts and the lock screen show as black in the picture.")
                                   : qsTr("Passwords, password prompts and the lock screen are never offered, and show as black if they open while you share.")
                    color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
            }

            // Sound: only once an app can be handed it (see ShareCard::soundSupported)
            Item {
                visible: Ask.soundSupported && !win.shot
                width: parent.width; height: 24
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: win.tab === "window" ? qsTr("Share this window’s sound") : qsTr("Share the computer’s sound")
                    color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                }
                FSwitch {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    checked: win.sound
                    Accessible.name: qsTr("Share the sound")
                    onToggled: (on) => win.sound = on
                }
            }

            // Next time, and the answer
            Item {
                width: parent.width
                height: 14 + 32
                Rectangle { width: parent.width; height: 1; color: win.popLine }
                Row {
                    visible: Ask.canRemember && !win.access
                    y: 14
                    height: 32
                    spacing: 8
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Next time")
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                    }
                    Item {
                        id: nextButton
                        anchors.verticalCenter: parent.verticalCenter
                        width: nextLabel.implicitWidth + 40; height: 30
                        Accessible.role: Accessible.ComboBox
                        Accessible.name: qsTr("Next time: %1").arg(nextLabel.text)
                        Rectangle {
                            anchors.fill: parent
                            radius: win.square ? 0 : 6
                            border.width: 1; border.color: win.t.sBorder
                            gradient: Gradient {
                                GradientStop { position: 0; color: win.t.sBg }
                                GradientStop { position: 1; color: win.t.sBg2 }
                            }
                            Rectangle { anchors.fill: parent; radius: parent.radius; color: nextMouse.containsMouse ? win.t.hover : "transparent" }
                        }
                        Text {
                            id: nextLabel
                            x: 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: win.nextTime === "allow" ? qsTr("Always allow") : qsTr("Ask every time")
                            color: win.t.sText; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                        PathIcon {
                            anchors.right: parent.right; anchors.rightMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            size: 12; lineWidth: 2.6
                            path: "M6 9l6 6l6-6"
                            color: win.t.sText
                        }
                        MouseArea {
                            id: nextMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: {
                                const p = nextButton.mapToItem(menu, 0, nextButton.height + 2)
                                menu.menuWidth = Math.max(nextButton.width, 180)
                                menu.openAt(p.x, p.y, [
                                    { id: "ask", label: qsTr("Ask every time"), checked: win.nextTime !== "allow" },
                                    { id: "allow", label: qsTr("Always allow"), checked: win.nextTime === "allow" }
                                ], false)
                            }
                        }
                    }
                }
                Row {
                    anchors.right: parent.right
                    y: 14
                    spacing: 8
                    FButton {
                        id: denyButton
                        text: win.access && Ask.denyLabel !== "" ? Ask.denyLabel : qsTr("Don’t allow"); onClicked: win.deny()
                        HoverHandler { id: denyButtonHover }
                        HoverTip { target: denyButton; hovered: denyButtonHover.hovered; text: denyButton.text + " (Esc)" }
                    }
                    FButton {
                        id: shareButton
                        primary: true
                        padding: 20
                        text: win.access ? (Ask.grantLabel !== "" ? Ask.grantLabel : qsTr("Allow")) : win.shot ? qsTr("Allow") : qsTr("Share")
                        enabled: win.canShare
                        onClicked: win.share()
                        HoverHandler { id: shareButtonHover }
                        HoverTip { target: shareButton; hovered: shareButtonHover.hovered; text: shareButton.text + " (Enter)" }
                    }
                }
            }
        }
    }

    ContextMenu {
        id: menu
        onChosen: (id) => {
            if (id.startsWith("choice\n")) {
                const parts = id.split("\n")
                win.setChoice(parts[1], parts[2])
            } else {
                win.nextTime = id
            }
        }
        onClosed: card.forceActiveFocus()
    }
}
