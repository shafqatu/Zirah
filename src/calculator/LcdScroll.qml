import QtQuick
import Zirah.Ui
import "Look.js" as Look

// A thin bar in the LCD's ink at the right of a screen, when there's more
// than fits; it can be dragged.
Item {
    id: bar
    required property Flickable flickable
    readonly property color ink: Look.ink(Theme.t)
    readonly property real ratio: flickable.visibleArea.heightRatio
    visible: ratio < 0.999
    anchors.right: flickable.right
    y: flickable.y
    width: 8; height: flickable.height
    Rectangle {
        anchors.right: parent.right
        y: bar.flickable.visibleArea.yPosition * bar.height
        width: mouse.containsMouse || mouse.pressed ? 4 : 2
        height: Math.max(16, bar.ratio * bar.height)
        color: Qt.rgba(bar.ink.r, bar.ink.g, bar.ink.b, 0.55)
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        property real grab: 0
        onPressed: (e) => grab = e.y - bar.flickable.visibleArea.yPosition * bar.height
        onPositionChanged: (e) => {
            if (!pressed) return
            const f = bar.flickable
            const frac = Math.max(0, Math.min(1 - bar.ratio, (e.y - grab) / bar.height))
            f.contentY = frac * f.contentHeight
        }
    }
}
