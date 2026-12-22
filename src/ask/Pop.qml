import QtQuick
import Zirah.Ui

// A card over the window, pointing from the control that opened it (the
// model chip, the style chip, the sidebar's model): above it when there's
// room, else below; a click outside or Escape closes it. On the theme's
// solid popover colour, as the apps' other menus.
Item {
    id: pop
    anchors.fill: parent
    visible: false
    z: 120
    property real cardWidth: 460
    property bool alignEnd: true             // the card's far edge lines up with the control's
    default property alias content: inner.data
    signal closed()
    // Never taller than the window: the rest scrolls (long words, Urdu's taller lines)
    readonly property real fullHeight: inner.childrenRect.height + 24
    readonly property real shownHeight: Math.min(fullHeight, pop.height - 16)
    // The control's top and bottom: the card keeps its place beside it as it grows
    property real atTop: 0
    property real atBottom: 0

    function openFor(item) {
        visible = true
        const p = item.mapToItem(pop, 0, 0)
        let x = alignEnd ? p.x + item.width - cardWidth : p.x
        x = Math.max(8, Math.min(x, pop.width - cardWidth - 8))
        atTop = p.y; atBottom = p.y + item.height
        card.x = x
        flick.contentY = 0
        card.forceActiveFocus()
    }
    function close() {
        if (!visible) return
        visible = false
        closed()
    }

    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onPressed: pop.close(); onWheel: (w) => w.accepted = true }
    Rectangle {
        id: card
        width: pop.cardWidth
        height: pop.shownHeight
        // above the control when there's room, else below, never past the window
        y: {
            let y = pop.atTop - height - 8
            if (y < 8) y = Math.min(pop.height - height - 8, pop.atBottom + 8)
            return Math.max(8, y)
        }
        radius: Look.popR
        color: Look.pop
        border.width: 1
        border.color: Look.popBorder
        focus: true
        Keys.onEscapePressed: pop.close()
        // A soft shadow (a hard one in Mono and the classic themes)
        Rectangle {
            z: -1
            x: Look.mono || Look.classic ? 3 : 0; y: Look.mono || Look.classic ? 3 : 6
            width: parent.width; height: parent.height
            radius: parent.radius
            color: Look.mono ? Look.ink : Look.classic ? Qt.rgba(0, 0, 0, 0.35) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, Look.dark ? 0.5 : 0.14)
        }
        MouseArea { anchors.fill: parent }   // clicks on the card stay on it
        Flickable {
            id: flick
            y: 12
            width: parent.width; height: parent.height - 24
            contentWidth: width; contentHeight: inner.height
            interactive: contentHeight > height
            clip: interactive
            boundsBehavior: Flickable.StopAtBounds
            Item {
                id: inner
                x: 12
                width: flick.width - 24
                height: childrenRect.height
            }
        }
        ScrollBar { flickable: flick; visible: flick.interactive; anchors.right: parent.right; anchors.top: flick.top; anchors.bottom: flick.bottom }
    }
}
