import QtQuick
import Zirah.Ui
import Zirah.Help
import "CpItems.js" as CpItems

// A topic's, an app's or a Control Panel page's picture, in the current look:
// "org.zirah.Files", "cp:displays", "allapps".
Item {
    id: pic
    property string icon: ""
    property int size: 48
    readonly property bool cp: icon.startsWith("cp:")
    width: size; height: size
    Tile { visible: pic.cp; size: pic.size; item: pic.cp ? CpItems.byId(pic.icon.slice(3)) : null }
    AppIcon { visible: !pic.cp && !all.visible; size: pic.size; appId: visible ? pic.icon : ""; icon: visible && pic.icon !== "" ? Help.app(pic.icon).icon : "" }
    FxIcon { id: all; visible: pic.icon === "allapps" || pic.icon === "trash"; size: pic.size; iconId: visible ? pic.icon : "" }
}
