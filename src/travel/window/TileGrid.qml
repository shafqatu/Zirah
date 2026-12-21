import QtQuick
import Zirah.Ui

// Three tiles in a row; more than nine scroll.
Flickable {
    id: flick
    property var tiles: []
    property Item area: null
    property string other: ""
    property bool holes: false
    property string empty: ""
    readonly property real cellW: Math.floor((width - 20) / 3)
    readonly property real cellH: Math.max(96, Math.floor((height - 20) / 3))
    signal sent(string key)
    signal parted(string key)
    contentWidth: width
    contentHeight: grid.height
    interactive: contentHeight > height + 1
    clip: interactive
    boundsBehavior: Flickable.StopAtBounds
    Grid {
        id: grid
        columns: 3; spacing: 10
        Repeater {
            model: flick.tiles
            PackTile {
                required property var modelData
                width: flick.cellW; height: flick.cellH
                what: modelData; area: flick.area; other: flick.other
                onSent: flick.sent(modelData.key)
                onParted: flick.parted(modelData.key)
            }
        }
        // Where the next one would go
        Rectangle { visible: flick.holes; width: flick.cellW; height: flick.cellH; radius: VirusLook.cardR; color: "transparent"; border.width: 1; border.color: TravelLook.dashed
            PathIcon { anchors.centerIn: parent; size: 20; path: TravelLook.icons.plus; color: Theme.c.muted; opacity: 0.6 }
        }
    }
    Line { visible: flick.tiles.length === 0 && flick.empty !== ""; x: flick.cellW + 24; y: (flick.cellH - height) / 2; width: flick.width - x; text: flick.empty; soft: true }
    WheelHandler {
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        enabled: flick.interactive
        onWheel: (e) => flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - (e.pixelDelta.y || e.angleDelta.y / 2)))
    }
}
