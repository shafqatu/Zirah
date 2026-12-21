import QtQuick
import Zirah.Ui

// The USB stick Zirah runs from: standing up (the sidebar, the tiles) or
// lying down (the disk cards), drawn in the board's 32- and 56-unit boxes
Item {
    id: pic
    property int size: 30
    property bool lying: false
    property bool chips: true
    readonly property real s: lying ? size / 56 : size / 32
    readonly property var p: Look.pic
    readonly property color line: Look.ssd.line
    readonly property real lw: Look.mono ? 1 : 0
    width: lying ? size : size
    height: lying ? size / 2 : size

    // Standing: metal on top, the body, its red cap
    Item {
        visible: !pic.lying
        anchors.fill: parent
        Rectangle { x: 11 * pic.s; y: 2 * pic.s; width: 10 * pic.s; height: 8 * pic.s; radius: pic.s; color: pic.p.metal; border.width: pic.lw; border.color: pic.line }
        Rectangle { x: 8 * pic.s; y: 9 * pic.s; width: 16 * pic.s; height: 21 * pic.s; radius: 3 * pic.s; color: pic.p.stick; border.width: pic.lw; border.color: pic.line }
        Rectangle { x: 8 * pic.s; y: 9 * pic.s; width: 16 * pic.s; height: 5 * pic.s; radius: 2 * pic.s; color: pic.p.stickCap }
        Rectangle { visible: pic.chips; x: 13.5 * pic.s; y: 4.3 * pic.s; width: 1.5 * pic.s; height: 1.4 * pic.s; color: Look.ssd.chip }
        Rectangle { visible: pic.chips; x: 17 * pic.s; y: 4.3 * pic.s; width: 1.5 * pic.s; height: 1.4 * pic.s; color: Look.ssd.chip }
    }
    // Lying down: the body, its cap on the left, the metal end on the right
    Item {
        visible: pic.lying
        anchors.fill: parent
        Rectangle { x: 40 * pic.s; y: 9 * pic.s; width: 12 * pic.s; height: 10 * pic.s; radius: pic.s; color: pic.p.metal; border.width: pic.lw; border.color: pic.line }
        Rectangle { x: 6 * pic.s; y: 5 * pic.s; width: 35 * pic.s; height: 18 * pic.s; radius: 4 * pic.s; color: pic.p.stick; border.width: pic.lw; border.color: pic.line }
        Rectangle { x: 6 * pic.s; y: 5 * pic.s; width: 9 * pic.s; height: 18 * pic.s; radius: 3 * pic.s; color: pic.p.stickCap }
    }
}
