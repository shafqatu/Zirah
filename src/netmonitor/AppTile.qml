import QtQuick
import Zirah.Ui

// An app's tile: its icon when the icon theme has one, else its first letter
// on the app's colour (white with a black edge in Mono).
Item {
    id: tile
    property string letter: ""
    property string appId: ""   // Zirah's apps show their illustrated icon (Zirah.Ui AppIcon)
    property string icon: ""
    property bool hasIcon: false
    property color light: "#94A3B8"
    property color dark: "#475569"
    property int size: 28
    readonly property bool mono: Look.mono
    readonly property bool showIcon: hasIcon && icon !== "" && !mono && image.status !== Image.Error && !drawn.illustrated
    width: size; height: size
    Accessible.ignored: true

    Rectangle {
        anchors.fill: parent
        visible: !tile.showIcon && !drawn.illustrated
        radius: Look.miniR
        border.width: tile.mono ? 1 : 0
        border.color: "#000000"
        gradient: Gradient {
            GradientStop { position: 0; color: tile.mono ? "#FFFFFF" : tile.light }
            GradientStop { position: 1; color: tile.mono ? "#FFFFFF" : tile.dark }
        }
        Text {
            anchors.centerIn: parent
            text: tile.letter
            color: tile.mono ? "#000000" : "#FFFFFF"
            font.family: Theme.t.font
            font.pixelSize: Math.round(tile.size * 0.43)
            font.weight: Font.Bold
        }
    }
    Image {
        id: image
        anchors.fill: parent
        visible: tile.showIcon
        source: tile.hasIcon && tile.icon !== "" && !tile.mono ? "image://themeicon/" + encodeURIComponent(tile.icon) : ""
        sourceSize: Qt.size(tile.size * 2, tile.size * 2)
        smooth: true
        asynchronous: true
    }
    AppIcon {
        id: drawn
        anchors.fill: parent
        size: tile.size
        appId: tile.appId
        // Zirah's own helpers (key "zirah:weather", "zirah:dictionary", …) name
        // their app's icon: its drawing, rather than a letter
        icon: /^org\.zirah\./.test(tile.icon) ? tile.icon : ""
        visible: illustrated
    }
}
