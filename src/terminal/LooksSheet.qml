import QtQuick
import Zirah.Ui
import Zirah.Terminal

// Terminal's Looks sheet, along the right of the page (it took the Colours
// sheet's place): three tabs, Colours, Background and Type, and their panes
// (ColoursPane, BackgroundPane, TypePane, which Settings shows too). "Your
// own colours" opens as a card beside it (SchemeEditor), to its left (to its
// right in a window turned round for Urdu: the window's turner does that).
// Pointing at a scheme tries it on the page (tried: a name); while colours
// are being made the page wears them (tried: the scheme itself). Esc closes
// the card, then the sheet.
Glass {
    id: sheet
    kind: "menu"
    property string themeName: ""
    property var baseLook: null           // the desktop theme's look (Looks.look)
    property var look: null               // what the page wears now
    property string page: "colours"       // colours | background | type
    property var readability: null        // { minContrast, before, curve } from Main, or null
    property string wallpaper: ""         // the desktop's picture, a path ("" for the theme's own drawing)
    property ContextMenu menu: null       // the window's menu, for the card's lists (Start from, Export)
    signal tried(var name)                // a scheme's name or a whole scheme; undefined when the pointer leaves
    signal closeRequested()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool square: t.appRadius === 0
    readonly property bool editing: editor.visible
    readonly property var pages: [{ id: "colours", label: qsTr("Colours") }, { id: "background", label: qsTr("Background") }, { id: "type", label: qsTr("Type", "lettering: font, size, spacing, cursor") }]
    readonly property real paneHeight: page === "background" ? backgroundPane.implicitHeight
                                     : page === "type" ? typePane.implicitHeight : coloursPane.implicitHeight
    implicitWidth: 404
    implicitHeight: flick.y + paneHeight + 18

    function show(p) { if (pages.some(x => x.id === p)) page = p }
    function stepPage(d) {
        const i = pages.findIndex(x => x.id === page)
        page = pages[(i + d + pages.length) % pages.length].id
    }
    /** "Your own colours" for a scheme: { name, isNew, startFrom, kind, bg, fg, … }. */
    function editScheme(s) { editor.open(s) }

    Keys.onEscapePressed: editor.visible ? editor.cancel() : closeRequested()
    // Closed with the card open: what was being made is let go
    onVisibleChanged: if (!visible && editor.visible) editor.cancel()
    onPageChanged: flick.contentY = 0
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Looks", "the terminal's colours, background and font")

    // ---- the tabs, and Close
    Item {
        id: head
        x: 14; y: 14
        width: parent.width - 28
        height: 32
        Rectangle {
            id: tabs
            width: parent.width - 34
            height: parent.height
            radius: sheet.square ? 0 : 10
            color: sheet.c.segBg
            border.width: sheet.c.segBorder === "transparent" ? 0 : 1
            border.color: sheet.c.segBorder
            activeFocusOnTab: true
            Accessible.role: Accessible.PageTabList
            Accessible.name: qsTr("Looks", "the terminal's colours, background and font")
            Keys.onLeftPressed: sheet.stepPage(-1)
            Keys.onRightPressed: sheet.stepPage(1)
            Row {
                x: 3; y: 3
                spacing: 2
                Repeater {
                    model: sheet.pages
                    delegate: Rectangle {
                        id: tab
                        required property var modelData
                        readonly property bool on: sheet.page === modelData.id
                        width: (tabs.width - 6 - 4) / 3
                        height: tabs.height - 6
                        radius: sheet.square ? 0 : 7
                        color: on ? sheet.c.segSelBg : (tabMouse.containsMouse ? sheet.c.hover : "transparent")
                        border.width: on && (Theme.t.bevel || sheet.c.mono) ? 1 : 0
                        border.color: sheet.c.mono ? sheet.c.text : sheet.c.segBorder
                        Accessible.role: Accessible.PageTab
                        Accessible.name: modelData.label
                        Accessible.selected: on
                        // A little lift under the chosen one, in the soft themes
                        Rectangle {
                            visible: tab.on && !sheet.square && !Theme.t.dark && Theme.t.style !== "gel"
                            z: -1
                            x: 0; y: 1
                            width: parent.width; height: parent.height
                            radius: parent.radius
                            color: Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08)
                        }
                        Text {
                            anchors.centerIn: parent
                            width: Math.min(implicitWidth, parent.width - 8)
                            horizontalAlignment: Text.AlignHCenter
                            text: tab.modelData.label
                            elide: Text.ElideRight
                            color: tab.on ? sheet.c.segSelText : sheet.c.segText
                            font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5)
                            font.weight: tab.on ? Font.DemiBold : Font.Normal
                        }
                        MouseArea { id: tabMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sheet.page = tab.modelData.id }
                    }
                }
            }
            Rectangle {
                visible: tabs.activeFocus
                anchors.fill: parent; anchors.margins: -3
                radius: sheet.square ? 0 : 13
                color: "transparent"
                border.width: 2; border.color: sheet.c.accent
            }
        }
        Rectangle {
            id: closeButton
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            width: 26; height: 26
            radius: sheet.square ? 0 : 6
            color: closeMouse.containsMouse ? sheet.t.hover : "transparent"
            activeFocusOnTab: true
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Close")
            Keys.onReturnPressed: sheet.closeRequested()
            Keys.onSpacePressed: sheet.closeRequested()
            PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2.6; path: "M6 6L18 18 M18 6L6 18"; color: sheet.t.text }
            MouseArea { id: closeMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sheet.closeRequested() }
            HoverTip { target: closeButton; hovered: closeMouse.containsMouse; text: qsTr("Close") + " (Esc)" }
            Rectangle {
                visible: closeButton.activeFocus
                anchors.fill: parent; anchors.margins: -2
                radius: sheet.square ? 0 : 8
                color: "transparent"
                border.width: 2; border.color: sheet.c.accent
            }
        }
    }

    // ---- the pane, scrolled when it's taller than the sheet
    Flickable {
        id: flick
        x: 1
        y: head.y + head.height + 11
        width: parent.width - 2
        height: Math.max(0, parent.height - y - 1)
        clip: true
        contentHeight: sheet.paneHeight + 16
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds

        ColoursPane {
            id: coloursPane
            x: 13
            width: flick.width - 26
            visible: sheet.page === "colours"
            themeName: sheet.themeName
            baseLook: sheet.baseLook
            wallpaper: sheet.wallpaper
            onTried: (name) => sheet.tried(name)
            onEditScheme: (s) => editor.open(s)
        }
        BackgroundPane {
            id: backgroundPane
            x: 13
            width: flick.width - 26
            visible: sheet.page === "background"
            look: sheet.look
            readability: sheet.readability
        }
        TypePane {
            id: typePane
            x: 13
            width: flick.width - 26
            visible: sheet.page === "type"
            baseLook: sheet.baseLook
            themeFont: sheet.t.monoFont
            themeSize: sheet.baseLook ? Math.round(sheet.baseLook.size * Theme.textScale) : 13
            themeLineSpacing: sheet.baseLook ? sheet.baseLook.lineHeight : 1.2
            themeCursor: sheet.baseLook ? sheet.baseLook.cursorShape : "block"
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: flick.top; anchors.bottom: parent.bottom; anchors.margins: 3 }

    // ---- "Your own colours", beside the sheet (over it when there's no room)
    SchemeEditor {
        id: editor
        z: 10
        readonly property real room: sheet.x                              // in the sheet's parent, to its left
        readonly property real across: sheet.parent ? sheet.parent.width - 16 : 560
        readonly property real down: sheet.parent ? sheet.parent.height - sheet.y - 8 : implicitHeight
        width: Math.min(560, across)
        height: Math.min(implicitHeight, down)
        x: Math.max(-room + 8, room >= width + 16 ? -width - 8 : sheet.width - width)
        y: 0
        wallpaper: sheet.wallpaper
        menu: sheet.menu
        onTryScheme: (s) => sheet.tried(s)
        onClosed: { sheet.tried(undefined); sheet.forceActiveFocus() }
    }
}
