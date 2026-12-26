import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Widgets
import Zirah.WidgetHost

// "Add widgets" (the canvas board WidgetsPlugins, step "Adding one"): Zirah's
// widgets and the person's own and shared ones. Click one and it goes to the
// first free spot; drag one out of the sheet and it goes where it's dropped. A
// widget file (.zwidget) opens here too, as the card that asks first
// (AddCard.qml). A full-screen surface over the desktop and under the top
// bar's cards, so a drop anywhere on the screen is a place.
Window {
    id: sheet
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool classic: t.style === "unix" || t.style === "gray"
    readonly property bool square: t.popRadius === 0
    readonly property bool rtl: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color accent: t.accent
    readonly property color popColor: t.popSolid
    property string tab: "zirah"
    readonly property var shown: Host.catalog.filter(w => tab === "zirah" ? w.kind === "zirah" : w.kind !== "zirah")
    // What is being dragged out: its entry, where it was taken, where it is now
    property var dragging: null
    property point grab
    property point at

    screen: {
        for (const s of Qt.application.screens) if (s.name === Host.sheetScreen) return s
        return Qt.application.screens[0]
    }
    // (layer-shell stretches it to the screen; the size is for pictures without a compositor)
    width: screen ? screen.width : 1280
    height: screen ? screen.height : 800
    color: "transparent"
    flags: Qt.FramelessWindowHint
    title: qsTr("Add widgets")
    visible: false
    Component.onCompleted: WidgetLayer.setup(sheet, WidgetLayer.Top,
                                             WidgetLayer.AnchorTop | WidgetLayer.AnchorBottom | WidgetLayer.AnchorLeft | WidgetLayer.AnchorRight,
                                             -1, WidgetLayer.KeyboardExclusive, "zirah-widgets-sheet")
    Connections {
        target: Host
        function onSheetChanged() {
            if (Host.sheetOpen) {
                sheet.tab = Host.card.title !== undefined || Host.card.error !== undefined ? "yours" : sheet.tab
                sheet.visible = true
                sheet.requestActivate()
                card.forceActiveFocus()
            } else {
                sheet.visible = false
                sheet.dragging = null
            }
        }
        function onCardChanged() { if (Host.card.title !== undefined) sheet.tab = "yours" }
    }

    // A click outside the sheet closes it; so does Escape
    MouseArea {
        anchors.fill: parent
        onClicked: Host.closeSheet()
    }

    Item {
        id: card
        width: 560
        height: body.implicitHeight + 32
        x: Math.round((sheet.width - width) / 2)
        y: 90
        focus: true
        Keys.onEscapePressed: Host.card.title !== undefined || Host.card.error !== undefined ? Host.cancelAdd() : Host.closeSheet()
        LayoutMirroring.enabled: sheet.rtl
        LayoutMirroring.childrenInherit: true
        // (clicks on the card stay on it)
        MouseArea { anchors.fill: parent }

        // The look's shadow: soft, or hard in Mono and the classic looks
        Rectangle {
            visible: !sheet.square
            anchors.fill: parent; anchors.topMargin: 8; anchors.bottomMargin: -8
            radius: frame.radius + 4
            color: Qt.rgba(0, 0, 0, sheet.t.dark ? 0.35 : 0.16)
        }
        Rectangle {
            visible: sheet.square
            x: sheet.mono ? 3 : 2; y: x; width: parent.width; height: parent.height
            color: sheet.mono ? "#000000" : sheet.t.popBorder
        }
        Rectangle {
            id: frame
            anchors.fill: parent
            radius: sheet.square ? 0 : Math.max(sheet.t.popRadius, 14)
            color: sheet.t.popSolid
            border.width: sheet.mono || sheet.classic ? (sheet.t.style === "unix" ? 2 : 1) : 1
            border.color: sheet.t.popBorder
        }

        Column {
            id: body
            x: 16; y: 16
            width: parent.width - 32
            spacing: 12

            Row {
                width: parent.width
                spacing: 10
                Text {
                    width: parent.width - tabs.width - 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Add widgets")
                    color: sheet.t.text
                    font.family: sheet.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.Bold
                    elide: Text.ElideRight
                }
                Segmented {
                    id: tabs
                    options: [{ label: qsTr("Zirah’s"), value: "zirah" }, { label: qsTr("Yours and shared"), value: "yours" }]
                    current: sheet.tab
                    onPicked: (v) => sheet.tab = v
                }
            }

            Grid {
                id: grid
                visible: sheet.shown.length > 0
                columns: 4
                columnSpacing: 10; rowSpacing: 10
                readonly property real cell: (body.width - 3 * columnSpacing) / 4
                Repeater {
                    model: sheet.shown
                    delegate: Rectangle {
                        id: tile
                        required property var modelData
                        required property int index
                        readonly property bool hot: tileMouse.containsMouse || tileMouse.pressed
                        width: grid.cell
                        height: 102
                        radius: sheet.square ? 0 : 10
                        color: hot ? (sheet.mono ? "#FFFFFF" : Qt.rgba(sheet.accent.r, sheet.accent.g, sheet.accent.b, 0.1)) : "transparent"
                        border.width: 1
                        border.color: hot ? (sheet.mono ? "#000000" : sheet.accent) : (sheet.mono ? "#000000" : sheet.t.divider)
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.title
                        Accessible.description: qsTr("Puts it on the desktop")

                        Rectangle {
                            id: pic
                            x: 8; y: 8; width: parent.width - 16; height: 64
                            radius: sheet.square ? 0 : 8
                            color: sheet.mono ? "#FFFFFF" : sheet.classic ? (sheet.t.style === "unix" ? "#C3C7D2" : "#FFFFFF")
                                 : Qt.rgba(sheet.accent.r, sheet.accent.g, sheet.accent.b, sheet.t.dark ? 0.12 : 0.06)
                            border.width: sheet.mono || sheet.classic ? 1 : 0
                            border.color: sheet.mono ? "#000000" : "#888888"
                            PathIcon {
                                anchors.centerIn: parent
                                path: tile.modelData.icon
                                size: 34
                                color: sheet.mono ? "#000000" : sheet.accent
                            }
                            // Already on the desktop: how many
                            Rectangle {
                                visible: tile.modelData.placed > 0
                                anchors.top: parent.top; anchors.right: parent.right; anchors.margins: 5
                                width: Math.max(18, n.implicitWidth + 8); height: 18
                                radius: sheet.square ? 0 : 9
                                color: sheet.mono ? "#000000" : sheet.accent
                                Text {
                                    id: n
                                    anchors.centerIn: parent
                                    text: Number(tile.modelData.placed).toLocaleString(Qt.locale(), "f", 0)
                                    color: sheet.mono ? "#FFFFFF" : sheet.t.onAccent
                                    font.family: sheet.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                                }
                            }
                        }
                        Text {
                            x: 6; width: parent.width - 12
                            y: pic.y + pic.height + 6
                            text: "\u2068" + tile.modelData.title + "\u2069"
                            horizontalAlignment: Text.AlignHCenter
                            color: sheet.t.text
                            font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        MouseArea {
                            id: tileMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            property point pressAt
                            onPressed: (e) => pressAt = Qt.point(e.x, e.y)
                            onPositionChanged: (e) => {
                                if (!pressed) return
                                // (the sheet's own point, where the picture below is drawn: in a window
                                // turned round for Urdu, Pashto or Arabic it isn't the screen's, src/language)
                                const p = mapToItem(sheet.contentItem, e.x, e.y)
                                if (sheet.dragging === null && Math.hypot(e.x - pressAt.x, e.y - pressAt.y) > 8) {
                                    sheet.dragging = tile.modelData
                                    sheet.grab = Qt.point(Math.min(pressAt.x, 40), Math.min(pressAt.y, 30))
                                }
                                if (sheet.dragging !== null) sheet.at = p
                            }
                            onReleased: (e) => {
                                if (sheet.dragging === null) return
                                const p = mapToItem(sheet.contentItem, e.x, e.y)
                                const w = sheet.dragging
                                sheet.at = p
                                // Where the picture is on the screen; the widget keeps the side it was held
                                // by (its right one in a window turned round for Urdu, Pashto or Arabic)
                                const g = ghost.mapToItem(null, 0, 0, ghost.width, ghost.height)
                                sheet.dragging = null
                                // Dropped on the sheet itself: nothing
                                if (p.x >= card.x && p.x <= card.x + card.width && p.y >= card.y && p.y <= card.y + card.height) return
                                Host.placeAt(w.widget, sheet.screen.name, Math.max(0, Math.round(Say.rightToLeft ? g.x + g.width - w.w : g.x)), Math.max(0, Math.round(g.y)))
                            }
                            onClicked: if (sheet.dragging === null) Host.place(tile.modelData.widget)
                        }
                    }
                }
            }

            // Nothing of the person's yet
            Column {
                visible: sheet.shown.length === 0
                width: parent.width
                spacing: 8
                topPadding: 10; bottomPadding: 10
                PathIcon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    path: "M4 4h7v7H4z M13 4h7v7h-7z M4 13h7v7H4z M16.5 13v7 M13 16.5h7"
                    size: 34
                    color: sheet.t.muted
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("No widgets of your own yet. Make one in Control Panel, or open a widget file (.zwidget) someone shared.")
                    color: sheet.t.muted
                    font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5)
                    wrapMode: Text.Wrap
                }
                PushButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("Make a widget…")
                    onClicked: Host.openControlPanel()
                }
            }

            Text {
                width: parent.width
                text: qsTr("Drag one onto the desktop, or click it. A widget file (.zwidget) opens here too, and says first what it may do.")
                color: sheet.t.muted
                font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
                lineHeight: 1.2
                wrapMode: Text.Wrap
            }
        }
    }

    // The card for a widget file, over the sheet
    AddCard {
        id: addCard
        x: Math.round((sheet.width - width) / 2)
        y: card.y + 60
        visible: Host.card.title !== undefined || Host.card.error !== undefined
    }

    // What is being dragged: the tile's picture under the pointer
    Rectangle {
        id: ghost
        visible: sheet.dragging !== null
        x: sheet.at.x - sheet.grab.x
        y: sheet.at.y - sheet.grab.y
        width: sheet.dragging ? Math.min(sheet.dragging.w, 300) : 0
        height: sheet.dragging ? Math.min(sheet.dragging.h, 206) : 0
        radius: sheet.square ? 0 : 16
        color: Qt.rgba(sheet.popColor.r, sheet.popColor.g, sheet.popColor.b, 0.85)
        border.width: sheet.mono ? 2 : 1
        border.color: sheet.mono ? "#000000" : sheet.accent
        PathIcon {
            anchors.centerIn: parent
            path: sheet.dragging ? sheet.dragging.icon : ""
            size: 40
            color: sheet.mono ? "#000000" : sheet.accent
        }
    }
}
