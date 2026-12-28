import QtQuick
import Zirah.Ui

// A line icon on a small tinted square (the design's icon boxes)
Rectangle {
    id: box
    property string icon: ""
    property string hue: "blue"
    property var lu
    property int boxSize: 30
    readonly property var fx: lu && lu.fx ? lu.fx[hue] : ({ wash: "transparent", line: "grey", ink: "black" })
    width: boxSize
    height: boxSize
    radius: Theme.c.square ? 0 : Math.round(boxSize * 0.27)
    color: fx.wash
    border.color: fx.line
    border.width: 1
    PathIcon {
        anchors.centerIn: parent
        size: Math.round(box.boxSize * 0.55)
        path: box.icon
        color: box.fx.ink
        lineWidth: 2
    }
}
