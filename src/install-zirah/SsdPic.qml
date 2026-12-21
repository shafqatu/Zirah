import QtQuick
import Zirah.Ui

// A disk (an M.2 SSD): the small one on the disk cards (56 × 28) or the big
// one in Repair's picture (132 × 92 box), with its golden contacts
Item {
    id: pic
    property bool big: false
    readonly property var d: Look.ssd
    readonly property real lw: Look.mono ? 1 : 0
    width: big ? 132 : 56
    height: big ? 92 : 28

    // Small
    Item {
        visible: !pic.big
        anchors.fill: parent
        Rectangle { x: 1; y: 4; width: 54; height: 20; radius: 2; color: pic.d.body; border.width: pic.lw; border.color: pic.d.line }
        Rectangle { x: 6; y: 8; width: 12; height: 12; radius: 1; color: pic.d.chip }
        Rectangle { x: 21; y: 8; width: 12; height: 12; radius: 1; color: pic.d.chip }
        Rectangle { x: 36; y: 9; width: 7; height: 10; radius: 1; color: pic.d.chip }
        Repeater {
            model: 7
            delegate: Rectangle { required property int index; x: 48; y: 6 + index * 2.6; width: 4; height: 1.4; color: pic.d.pins }
        }
    }
    // Big
    Item {
        visible: pic.big
        anchors.fill: parent
        Rectangle { x: 2; y: 20; width: 124; height: 54; radius: 6; color: pic.d.body; border.width: Look.mono ? 1.5 : 0; border.color: pic.d.line }
        Rectangle { x: 10; y: 30; width: 22; height: 22; radius: 2; color: pic.d.chip }
        Rectangle { x: 88; y: 30; width: 22; height: 22; radius: 2; color: pic.d.chip }
        Repeater {
            model: 12
            delegate: Rectangle { required property int index; x: 114.5; y: 26 + index * 3.6; width: 7; height: 2; color: pic.d.pins }
        }
    }
}
