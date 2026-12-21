import QtQuick
import Zirah.Ui

// An app's icon as the dock shows it, from the firewall's name for it
// ("app:org.zirah.Mail", "flatpak:org.example.Paint", "windows:tinytasks");
// the first letter of its name when it has none.
Item {
    id: pic
    property string key: ""
    property string icon: ""
    property string name: ""
    property int size: 26
    width: size; height: size
    readonly property bool file: icon.startsWith("/")
    AppIcon {
        id: tile
        anchors.fill: parent
        size: pic.size
        radius: Math.min(Theme.t.tileRadius, Math.round(pic.size * 0.24))
        appId: pic.key === "system" ? "org.zirah.ControlPanel" : /^(app|flatpak):/.test(pic.key) ? pic.key.replace(/^[a-z]+:/, "") : /^org\.zirah\./.test(pic.icon) ? pic.icon : pic.key
        icon: pic.icon
    }
    Text {
        anchors.centerIn: parent
        visible: pic.icon === "" && !tile.illustrated
        text: pic.name.slice(0, 1).toUpperCase()
        color: Theme.t.iconMono ? "#000000" : tile.t.dark ? "#FFFFFF" : "#334155"
        font.family: Theme.t.font; font.pixelSize: Math.round(pic.size * 0.5); font.weight: Font.Bold
    }
}
