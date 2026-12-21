import QtQuick
import Zirah.Ui

// An app in the diary: a Windows program's own picture, or the app's icon
// with its Linux box's letter in the corner.
Item {
    id: di
    property var app: ({})               // {key, kind, name, icon, letter, hue}
    property int size: 32
    width: size; height: size
    readonly property string icon: app.icon || ""
    readonly property bool win: (app.key || "").startsWith("windows:") && (icon === "" || icon.startsWith("/"))
    Loader {
        anchors.fill: parent
        sourceComponent: di.win ? winPart : appPart
    }
    Component { id: winPart; WinIcon { size: di.size; source: di.icon; name: di.app.name || ""; key: (di.app.key || "").slice(8) } }
    Component { id: appPart; AppIcon { size: di.size; appId: di.icon.startsWith("org.zirah.") ? di.icon : (di.app.key || "").replace(/^flatpak:/, ""); icon: di.icon; badge: di.app.letter || ""; badgeColor: di.app.hue || "#64748B" } }
}
