import QtQuick
import Zirah.Ui
import Zirah.Shell
import "Arrange.js" as Arrange

// Arrange's little screens (the board SnapLayoutsA): one for each layout the
// window's screen gets (Arrange.setFor), split into its parts. The card under
// the maximize button has them 96 × 60 with their names under them
// (ArrangeScreen.qml); the Window card 72 × 45 without (WindowMenu.qml).
// A part lights up under the pointer or the keys (`hot`); the part the window
// is in now is ringed (`here`).
// (upright: the left half of the screen is on the left in every language, and
// the arrow keys go the way they point)
Grid {
    id: tiles
    property bool upright: true
    property var layoutIds: []            // the layouts (Arrange.setFor)
    property bool tall: false             // a screen turned on its side
    property int tileW: 96
    property int tileH: 60
    property real pad: 4
    property real gap: 3
    property bool labels: true
    property bool tips: false             // each part's name as a tip (the Window card's: no names under them)
    property bool litLabel: true          // a lit little screen keeps its name under it (the card's own tip covers it: false)
    property var hot: null                // {tile, part}
    property var here: null               // {layout, part}
    signal entered(int tile, int part)
    signal exited(int tile, int part)
    signal picked(int tile, int part)
    // The part's own place on the screen, for a tip under it (in this item)
    function partRect(tile, part) {
        const cell = cells.itemAt(tile)
        if (!cell) return Qt.rect(0, 0, 0, 0)
        const z = cell.zoneAt(part)
        return z ? z.mapToItem(tiles, 0, 0, z.width, z.height) : Qt.rect(0, 0, 0, 0)
    }
    function tileRect(tile) {
        const cell = cells.itemAt(tile)
        return cell ? cell.screenItem.mapToItem(tiles, 0, 0, cell.screenItem.width, cell.screenItem.height) : Qt.rect(0, 0, 0, 0)
    }
    columns: 3
    columnSpacing: labels ? 10 : 8
    rowSpacing: labels ? 10 : 6

    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool unix: t.style === "unix"
    readonly property bool gray: t.style === "gray"
    readonly property bool classic: unix || gray
    readonly property bool gel: t.style === "gel"
    readonly property bool dk: t.dark === true
    readonly property bool night: Theme.night
    function a(c, alpha) { const q = Qt.color(c); return Qt.rgba(q.r, q.g, q.b, alpha) }
    // How each look paints them (the board's snapKit)
    readonly property color tileBg: mono ? t.popSolid : unix ? (night ? "#2A2F3A" : "#9EA3B2") : gray ? (night ? "#2A2A2A" : "#C8C8C8")
                                  : gel ? t.tOff : dk ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.09)
    readonly property color tileBorder: mono ? t.text : gel ? t.tOffBorder : "transparent"
    readonly property color zonePlain: mono ? t.popSolid : unix ? (night ? "#3A3F4B" : "#C3C7D2") : gray ? (night ? "#555555" : "#EEEEEE")
                                     : gel ? (night ? "#4B5563" : "#FFFFFF") : dk ? Qt.rgba(1, 1, 1, 0.26) : Qt.rgba(1, 1, 1, 0.92)
    readonly property color zonePlain2: gel ? (night ? "#374151" : "#EEF1F5") : zonePlain
    readonly property color zoneHot: mono ? t.text : classic ? t.selBg : gel ? "#6AA4F0" : t.accent
    readonly property color zoneHot2: gel ? "#2F72DA" : zoneHot
    readonly property color ring: mono ? t.text : classic ? t.selBg : t.accent

    // Sunk or raised, as the classic looks draw their edges
    component Bevel: Item {
        property bool sunk: false
        readonly property color hi: sunk ? tiles.t.bevelDark : tiles.t.bevelLight
        readonly property color lo: sunk ? tiles.t.bevelLight : tiles.t.bevelDark
        width: parent ? parent.width : 0
        height: parent ? parent.height : 0
        Rectangle { width: parent.width; height: 1; color: parent.hi }
        Rectangle { width: 1; height: parent.height; color: parent.hi }
        Rectangle { y: parent.height - 1; width: parent.width; height: 1; color: parent.lo }
        Rectangle { x: parent.width - 1; width: 1; height: parent.height; color: parent.lo }
    }

    Repeater {
        id: cells
        model: tiles.layoutIds
        delegate: Column {
            id: cell
            required property string modelData
            required property int index
            readonly property var layout: Arrange.layouts[modelData] || { label: "", parts: [] }
            readonly property bool lit: !!tiles.hot && tiles.hot.tile === index && tiles.hot.part !== undefined
            readonly property Item screenItem: screen
            function zoneAt(i) { return zones.itemAt(i) }
            width: tiles.tileW
            spacing: 5
            Rectangle {
                id: screen
                anchors.horizontalCenter: parent.horizontalCenter
                width: tiles.tall ? Math.round(tiles.tileW * 0.52) : tiles.tileW
                height: tiles.tall ? Math.round(tiles.tileH * 1.3) : tiles.tileH
                radius: tiles.classic || tiles.mono ? 0 : 6
                color: tiles.tileBg
                border.width: tiles.mono || tiles.gel ? 1 : 0
                border.color: tiles.tileBorder
                Bevel { visible: tiles.classic; sunk: true }
                readonly property real iw: width - 2 * tiles.pad
                readonly property real ih: height - 2 * tiles.pad
                Repeater {
                    id: zones
                    model: cell.layout.parts
                    delegate: Rectangle {
                        id: zone
                        required property var modelData
                        required property int index
                        readonly property var p: modelData
                        readonly property bool hot: cell.lit && tiles.hot.part === index
                        readonly property bool isHere: !!tiles.here && tiles.here.layout === cell.modelData && tiles.here.part === index
                        readonly property real x0: tiles.pad + p[0] * screen.iw + (p[0] > 0.001 ? tiles.gap / 2 : 0)
                        readonly property real x1: tiles.pad + (p[0] + p[2]) * screen.iw - (p[0] + p[2] < 0.999 ? tiles.gap / 2 : 0)
                        readonly property real y0: tiles.pad + p[1] * screen.ih + (p[1] > 0.001 ? tiles.gap / 2 : 0)
                        readonly property real y1: tiles.pad + (p[1] + p[3]) * screen.ih - (p[1] + p[3] < 0.999 ? tiles.gap / 2 : 0)
                        x: x0; y: y0; width: x1 - x0; height: y1 - y0
                        radius: tiles.classic || tiles.mono ? 0 : 3
                        gradient: tiles.gel ? zoneGrad : null
                        Gradient {
                            id: zoneGrad
                            GradientStop { position: 0; color: zone.hot ? tiles.zoneHot : tiles.zonePlain }
                            GradientStop { position: 1; color: zone.hot ? tiles.zoneHot2 : tiles.zonePlain2 }
                        }
                        color: hot ? tiles.zoneHot : tiles.zonePlain
                        border.width: tiles.mono || tiles.gel || (!tiles.classic && !tiles.dk) ? 1 : 0
                        border.color: tiles.mono ? tiles.t.text : tiles.gel ? (hot ? "#2458B8" : (tiles.night ? "#0B0F16" : "#B9C0CB"))
                                    : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.06)
                        Bevel { visible: tiles.classic && !zone.isHere }
                        // Where the window is now
                        Rectangle {
                            visible: zone.isHere
                            anchors.fill: parent
                            radius: parent.radius
                            color: "transparent"
                            border.width: 2
                            border.color: tiles.ring
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: Arrange.say(zone.p[4])
                        Accessible.onPressAction: tiles.picked(cell.index, zone.index)
                        MouseArea {
                            id: zm
                            anchors.fill: parent
                            // (parts meet with a gap: half of it is each one's)
                            anchors.margins: -tiles.gap / 2
                            hoverEnabled: true
                            onContainsMouseChanged: containsMouse ? tiles.entered(cell.index, zone.index) : tiles.exited(cell.index, zone.index)
                            onClicked: tiles.picked(cell.index, zone.index)
                        }
                        HoverTip { target: zone; hovered: tiles.tips && zm.containsMouse; text: Arrange.say(zone.p[4]) }
                    }
                }
            }
            Text {
                visible: tiles.labels
                opacity: cell.lit && !tiles.litLabel ? 0 : 1
                anchors.horizontalCenter: parent.horizontalCenter
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: Arrange.say(cell.layout.label)
                color: cell.lit ? tiles.t.text : tiles.t.muted
                font.family: tiles.t.font
                font.pixelSize: Theme.fs(11.5)
                font.weight: cell.lit ? Font.Bold : Font.Medium
            }
        }
    }
}
