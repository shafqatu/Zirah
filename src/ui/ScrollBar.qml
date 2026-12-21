import QtQuick
import Zirah.Ui

// A thin scroll bar for a Flickable: shows how far along you are and can be
// dragged. Place it over the flickable's right (or bottom) edge.
Item {
    id: bar
    required property Flickable flickable
    property bool horizontal: false
    readonly property var t: Theme.t
    readonly property real ratio: horizontal ? flickable.visibleArea.widthRatio : flickable.visibleArea.heightRatio
    readonly property real pos: horizontal ? flickable.visibleArea.xPosition : flickable.visibleArea.yPosition
    readonly property bool needed: ratio < 0.999
    readonly property bool square: t.appRadius === 0
    readonly property bool hot: mouse.containsMouse || mouse.pressed
    visible: needed
    implicitWidth: horizontal ? 0 : 12
    implicitHeight: horizontal ? 12 : 0

    // Classic themes get a visible track, like their scroll bars
    Rectangle {
        anchors.fill: parent
        visible: bar.square
        color: bar.t.style === "mono" ? bar.t.cBg : Qt.rgba(0, 0, 0, 0.06)      // the page's colour (white, or black in Mono Inverted)
        border.width: bar.t.style === "mono" ? 1 : 0
        border.color: bar.t.cText
    }

    Rectangle {
        id: thumb
        readonly property real length: Math.max(28, (bar.horizontal ? bar.width : bar.height) * bar.ratio)
        readonly property real travel: (bar.horizontal ? bar.width : bar.height) - length
        readonly property real at: Math.max(0, Math.min(travel, travel * bar.pos / Math.max(0.0001, 1 - bar.ratio)))
        x: bar.horizontal ? at : (bar.square ? 1 : (bar.hot ? 2 : 4))
        y: bar.horizontal ? (bar.square ? 1 : (bar.hot ? 2 : 4)) : at
        width: bar.horizontal ? length : bar.width - x - (bar.square ? 1 : 2)
        height: bar.horizontal ? bar.height - y - (bar.square ? 1 : 2) : length
        radius: bar.square ? 0 : Math.min(width, height) / 2
        color: bar.square ? (bar.t.style === "mono" ? bar.t.cText : bar.t.sideSolid)
                          : Qt.rgba(Qt.color(bar.t.cText).r, Qt.color(bar.t.cText).g, Qt.color(bar.t.cText).b, bar.hot ? 0.45 : 0.28)
        border.width: bar.square && bar.t.style !== "mono" ? 1 : 0
        border.color: bar.t.cMuted
        Behavior on x { enabled: !bar.horizontal; NumberAnimation { duration: Theme.durFast } }
        Behavior on y { enabled: bar.horizontal; NumberAnimation { duration: Theme.durFast } }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        property real grab: -1
        function scrollTo(p) {
            const f = bar.flickable
            const travel = thumb.travel
            if (travel <= 0) return
            const frac = Math.max(0, Math.min(1, p / travel))
            if (bar.horizontal) f.contentX = frac * (f.contentWidth - f.width) + f.originX
            else f.contentY = frac * (f.contentHeight - f.height) + f.originY
        }
        onPressed: (e) => {
            const p = bar.horizontal ? e.x : e.y
            // On the thumb: drag it. Elsewhere: jump there.
            if (p >= thumb.at && p <= thumb.at + thumb.length) grab = p - thumb.at
            else { grab = thumb.length / 2; scrollTo(p - grab) }
        }
        onPositionChanged: (e) => { if (pressed && grab >= 0) scrollTo((bar.horizontal ? e.x : e.y) - grab) }
        onReleased: grab = -1
    }
}
