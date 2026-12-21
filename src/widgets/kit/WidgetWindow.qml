import QtQuick
import QtQuick.Window
import Zirah.Ui

// Shows one widget on the desktop (src/widgets/CONTRACT.md, "Showing a
// widget"): a window on the compositor's Bottom layer, under every window and
// card, over the wallpaper and the desktop's icons, anchored top-left at the
// placement (px, py: the card's top-left on its screen, logical pixels,
// counted from the screen's own corner: exclusive zone -1). As big as the
// widget plus room for its shadow; only the card takes clicks.
//
// Dragging the card moves it (the surface's margins change, as Screenshot's
// pins move); letting go says moved(screen, x, y). A right click (or a long
// press) opens a small menu inside the card: the extra rows given
// (Zirah's own widgets: [{ name, label }], extraPicked(name)), then
// "Remove" (removeAsked()). Keyboard: none.
//
//     WidgetWindow { screenName: "DP-1"; px: 40; py: 80; Loader { source: … } }
//
// The content is the widget's Item (a Widget, or a Loader of one); with
// autoOpen false, whoever made it calls open() once the widget is in.
Window {
    id: win
    property string screenName: ""
    property int px: 0
    property int py: 0
    property var extraRows: []
    property bool autoOpen: true
    default property alias content: holder.data
    signal moved(string screen, int x, int y)
    signal removeAsked()
    signal extraPicked(string name)

    readonly property int pad: 24          // room for the shadow
    readonly property int cardW: Math.max(120, Math.min(480, Math.round(holder.childrenRect.width)))
    readonly property int cardH: Math.max(120, Math.min(480, Math.round(holder.childrenRect.height)))
    readonly property Item first: holder.children.length > 0 ? holder.children[0] : null
    // A Loader's widget, or the Widget itself
    readonly property var widgetItem: first && first.item !== undefined ? first.item : first

    screen: {
        for (const s of Qt.application.screens) if (s.name === screenName) return s
        return Qt.application.screens[0]
    }
    readonly property string onScreen: screen ? screen.name : screenName
    readonly property real scrW: screen ? screen.width : 1920
    readonly property real scrH: screen ? screen.height : 1080
    width: cardW + 2 * pad
    height: cardH + 2 * pad
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus
    visible: false
    title: widgetItem && widgetItem.title ? widgetItem.title : qsTr("Widget")

    // Where the card is: the surface's margins are these less the shadow's room
    property int cardX: px
    property int cardY: py
    onPxChanged: if (!drag.active) moveTo(px, py)
    onPyChanged: if (!drag.active) moveTo(px, py)

    property bool opened: false
    function open() {
        if (opened) return
        opened = true
        WidgetLayer.setup(win, WidgetLayer.Bottom, WidgetLayer.AnchorTop | WidgetLayer.AnchorLeft, -1, WidgetLayer.KeyboardNone,
                          "zirah-widget", cardY - pad, 0, 0, cardX - pad)
        appliedX = cardX
        appliedY = cardY
        updateInput()
        visible = true
    }
    Component.onCompleted: if (autoOpen) Qt.callLater(open)

    function updateInput() {
        if (opened) WidgetLayer.setInputRects(win, [{ x: pad, y: pad, width: cardW, height: cardH }])
    }
    onCardWChanged: updateInput()
    onCardHChanged: updateInput()
    // The window is the widget's size, whatever a widget sets on it
    onWidthChanged: if (width !== cardW + 2 * pad) Qt.callLater(() => { win.width = Qt.binding(() => win.cardW + 2 * win.pad) })
    onHeightChanged: if (height !== cardH + 2 * pad) Qt.callLater(() => { win.height = Qt.binding(() => win.cardH + 2 * win.pad) })

    function moveTo(left, top) {
        cardX = Math.round(Math.max(40 - cardW, Math.min(scrW - 40, left)))
        cardY = Math.round(Math.max(0, Math.min(scrH - 40, top)))
        if (!opened) return
        WidgetLayer.setMargins(win, cardY - pad, 0, 0, cardX - pad)
        nudge.flip = !nudge.flip       // a frame, which carries the new place
        win.requestUpdate()
    }
    // Where the compositor has the surface now: the place sent with the last frame
    property int appliedX: 0
    property int appliedY: 0
    onFrameSwapped: { appliedX = cardX; appliedY = cardY }

    // One pixel that changes, so a move always comes with a frame
    Rectangle {
        id: nudge
        property bool flip: false
        width: 1; height: 1
        color: Qt.rgba(0, 0, 0, flip ? 1 / 255 : 2 / 255)
    }

    readonly property var menuRows: {
        const rows = []
        const extra = extraRows || []
        for (let i = 0; i < extra.length; ++i)
            if (extra[i] && extra[i].name) rows.push({ name: String(extra[i].name), label: String(extra[i].label || extra[i].name), line: false, remove: false })
        if (rows.length) rows.push({ name: "", label: "", line: true, remove: false })
        rows.push({ name: "remove", label: qsTr("Remove"), line: false, remove: true })
        return rows
    }

    Item {
        id: cardArea
        x: win.pad
        y: win.pad
        width: win.cardW
        height: win.cardH

        Item { id: holder }

        HoverHandler { id: cardHover }
        DragHandler {
            id: drag
            target: null
            cursorShape: active ? Qt.ClosedHandCursor : Qt.ArrowCursor
            property point startCard
            property point startAt
            onActiveChanged: {
                if (active) {
                    menu.visible = false
                    startCard = Qt.point(win.cardX, win.cardY)
                    const p = centroid.scenePressPosition
                    startAt = Qt.point(win.appliedX + p.x, win.appliedY + p.y)
                } else {
                    win.moved(win.onScreen, win.cardX, win.cardY)
                }
            }
            onCentroidChanged: {
                if (!active) return
                const p = centroid.scenePosition
                win.moveTo(startCard.x + win.appliedX + p.x - startAt.x, startCard.y + win.appliedY + p.y - startAt.y)
            }
        }
        TapHandler {
            acceptedButtons: Qt.RightButton
            onTapped: (point) => menu.openAt(point.position.x, point.position.y)
        }
        TapHandler {
            acceptedButtons: Qt.LeftButton
            gesturePolicy: TapHandler.DragThreshold
            onTapped: menu.visible = false
            onLongPressed: menu.openAt(point.position.x, point.position.y)
        }

        // The menu's shadow (none in the square looks, whose border is black)
        Rectangle {
            visible: menu.visible && !Look.square
            z: 99
            x: menu.x - 1; y: menu.y + 1
            width: menu.width + 2; height: menu.height + 3
            radius: menu.radius + 1
            color: Look.menuShadow
        }
        Rectangle {
            id: menu
            visible: false
            z: 100
            width: Math.min(cardArea.width - 8, Math.max(150, rowsColumn.implicitWidth + 8))
            height: rowsColumn.implicitHeight + 8
            radius: Look.square ? 0 : 8
            color: Look.menuBg
            border.width: 1
            border.color: Look.menuBorder
            LayoutMirroring.enabled: Look.rtl
            LayoutMirroring.childrenInherit: true
            Accessible.role: Accessible.PopupMenu

            function openAt(x, y) {
                menu.x = Math.max(4, Math.min(cardArea.width - width - 4, x))
                menu.y = Math.max(4, Math.min(cardArea.height - height - 4, y))
                visible = true
            }

            HoverHandler { id: menuHover }
            TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds }   // a click on the menu stays there
            Column {
                id: rowsColumn
                x: 4
                y: 4
                Repeater {
                    model: win.menuRows
                    delegate: Item {
                        id: row
                        required property var modelData
                        width: menu.width - 8
                        implicitWidth: label.implicitWidth + 24
                        height: modelData.line ? 9 : 30
                        Accessible.role: modelData.line ? Accessible.Separator : Accessible.MenuItem
                        Accessible.name: modelData.label
                        Rectangle {
                            visible: row.modelData.line
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width; height: 1
                            color: Look.line
                        }
                        Rectangle {
                            anchors.fill: parent
                            visible: !row.modelData.line && rowHover.hovered
                            radius: Look.square ? 0 : 5
                            color: Look.hover
                        }
                        Text {
                            id: label
                            visible: !row.modelData.line
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: parent.left
                            anchors.leftMargin: 10
                            width: parent.width - 20
                            text: row.modelData.label
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: Look.menuInk
                            font.family: Look.font
                            font.pixelSize: Theme.fs(13)
                        }
                        HoverHandler { id: rowHover; enabled: !row.modelData.line }
                        TapHandler {
                            enabled: !row.modelData.line
                            gesturePolicy: TapHandler.ReleaseWithinBounds   // the widget under it doesn't hear it
                            onTapped: {
                                menu.visible = false
                                if (row.modelData.remove) win.removeAsked()
                                else win.extraPicked(row.modelData.name)
                            }
                        }
                    }
                }
            }
        }
        // No keyboard and no grab: the menu closes itself once the pointer has left the card
        Timer {
            interval: 1500
            running: menu.visible && !cardHover.hovered && !menuHover.hovered
            onTriggered: menu.visible = false
        }
    }
}
