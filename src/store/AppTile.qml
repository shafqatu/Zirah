import QtQuick
import QtQuick.Effects
import Zirah.Ui
import Zirah.Store

// An app's icon: Flathub's picture (Flatpak keeps it with the app list), or
// a drawn tile for the made-up sample apps and for apps without a picture.
Item {
    id: tile
    property string icon: ""        // file:// URL, "sample:#HUE|glyph", or ""
    property string appId: ""
    property string name: ""
    property int size: 40
    readonly property bool drawn: icon === "" || icon.startsWith("sample:") || pic.status === Image.Error
    readonly property string hue: icon.startsWith("sample:") ? icon.slice(7).split("|")[0] : Look.hueOf(appId)
    readonly property string glyph: icon.startsWith("sample:") ? icon.split("|")[1] : ""
    width: size; height: size

    Image {
        id: pic
        anchors.fill: parent
        visible: !tile.drawn
        source: tile.icon !== "" && !tile.icon.startsWith("sample:") ? tile.icon : ""
        sourceSize: Qt.size(tile.size * 2, tile.size * 2)
        fillMode: Image.PreserveAspectFit
        smooth: true
        asynchronous: true
        readonly property bool toned: Look.mono || Look.unix
        layer.enabled: toned && !tile.drawn
        layer.effect: MultiEffect {
            saturation: Look.mono ? -1 : -0.45
            contrast: Look.mono ? 0.55 : 0
        }
    }
    Rectangle {
        anchors.fill: parent
        visible: tile.drawn
        radius: Look.square ? 0 : Math.round(tile.size * 0.24)
        readonly property var wash: Look.heroOf(tile.hue)
        gradient: Gradient {
            GradientStop { position: 0; color: Look.mono ? "#FFFFFF" : (Look.dark ? Look.rgba(tile.hue, 0.32) : Look.mix(tile.hue, "#FFFFFF", 0.8)) }
            GradientStop { position: 1; color: Look.mono ? "#FFFFFF" : (Look.dark ? Look.rgba(tile.hue, 0.18) : Look.mix(tile.hue, "#FFFFFF", 0.9)) }
        }
        border.width: Look.mono || Look.classic ? 1 : 0
        border.color: Look.mono ? "#000000" : Look.cardBorder
        PathIcon {
            visible: tile.glyph !== ""
            anchors.centerIn: parent
            path: Look.icons[tile.glyph] || tile.glyph
            size: Math.round(tile.size * 0.55)
            lineWidth: 2.2
            color: Look.mono ? "#000000" : (Look.dark ? Look.mix(tile.hue, "#FFFFFF", 0.35) : tile.hue)
        }
        Text {
            visible: tile.glyph === ""
            anchors.centerIn: parent
            text: (tile.name || tile.appId.split(".").pop() || "?").charAt(0).toUpperCase()
            color: Look.mono ? "#000000" : (Look.dark ? Look.mix(tile.hue, "#FFFFFF", 0.35) : tile.hue)
            font.family: Theme.t.font; font.pixelSize: Math.round(tile.size * 0.5); font.weight: Font.Bold
        }
    }
}
