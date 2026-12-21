import QtQuick
import Zirah.Ui

// The screen dimmed around what will be taken: four pieces around a hole (or
// the whole screen when there is no hole). Mono shades with a one-bit pattern.
Item {
    id: shade
    property rect hole: Qt.rect(0, 0, 0, 0)
    readonly property bool hasHole: hole.width > 0 && hole.height > 0

    component Part: Item {
        Rectangle { anchors.fill: parent; color: Look.shade; visible: !Look.checkerShade }
        Image {
            anchors.fill: parent
            visible: Look.checkerShade
            source: visible ? "image://shot/checker" : ""
            fillMode: Image.Tile
            smooth: false
        }
    }

    // Above, below, left and right of the hole
    Part { x: 0; y: 0; width: shade.width; height: shade.hasHole ? Math.max(0, shade.hole.y) : shade.height }
    Part {
        visible: shade.hasHole
        x: 0; y: shade.hole.y + shade.hole.height
        width: shade.width; height: Math.max(0, shade.height - y)
    }
    Part {
        visible: shade.hasHole
        x: 0; y: shade.hole.y
        width: Math.max(0, shade.hole.x); height: shade.hole.height
    }
    Part {
        visible: shade.hasHole
        x: shade.hole.x + shade.hole.width; y: shade.hole.y
        width: Math.max(0, shade.width - x); height: shade.hole.height
    }
}
