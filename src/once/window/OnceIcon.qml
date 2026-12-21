import QtQuick
import Zirah.Ui
import Zirah.Once

// What it is: the program's own picture when it has one, else a tile by its kind.
Item {
    id: icon
    property string source: ""      // a file, or an icon theme's name
    property string kind: ""
    property string type: ""
    property int size: 48
    width: size; height: size
    readonly property var drawn: Look.kindTile(kind, type)
    Image {
        id: own
        anchors.fill: parent
        source: icon.source.startsWith("/") ? "file://" + icon.source : ""
        sourceSize: Qt.size(icon.size * 2, icon.size * 2)
        fillMode: Image.PreserveAspectFit
        smooth: true; mipmap: true
        visible: status === Image.Ready
    }
    Rectangle {
        anchors.fill: parent
        visible: !own.visible
        radius: Look.rowRadius
        color: icon.drawn.tone.bg
        border.width: Look.mono ? 1 : 0; border.color: Look.ink
        PathIcon { anchors.centerIn: parent; size: Math.round(icon.size * 0.54); lineWidth: 1.8; path: icon.drawn.path; color: icon.drawn.tone.ink }
    }
}
