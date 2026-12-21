import QtQuick
import Zirah.Ui

// The app's own icon, read from its package (a file in the cache), or the
// icon theme's generic app when the package has none.
Item {
    id: icon
    property string source: ""
    property int size: 48
    width: size; height: size
    Image {
        id: own
        anchors.fill: parent
        source: icon.source
        sourceSize: Qt.size(icon.size * 2, icon.size * 2)
        fillMode: Image.PreserveAspectFit
        smooth: true; mipmap: true
        visible: status === Image.Ready
    }
    Image {
        id: generic
        anchors.fill: parent
        readonly property bool wanted: icon.source === "" || own.status === Image.Error
        visible: wanted && status === Image.Ready
        source: wanted ? "image://themeicon/application-x-executable" : ""
        sourceSize: Qt.size(icon.size * 2, icon.size * 2)
        fillMode: Image.PreserveAspectFit
        smooth: true
    }
    // No icon theme either: a plain app window on a tile
    IconTile {
        visible: generic.wanted && generic.status !== Image.Ready
        anchors.centerIn: parent
        size: Math.round(icon.size * 0.86)
        path: "M4 5h16v14H4z M4 9h16 M7 7h.01 M9.5 7h.01"
        fg: "#475569"; bg: "#E2E8F0"
    }
}
