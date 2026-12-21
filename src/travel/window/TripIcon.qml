import QtQuick
import Zirah.Ui

// What a tile shows: one of Zirah's drawn icons, or a line icon in its box.
Item {
    id: icon
    property var what: ({})
    property int size: 40
    implicitWidth: size; implicitHeight: size
    FxIcon { id: pic; visible: !!icon.what.fx; iconId: icon.what.fx || ""; size: icon.size }
    IconBox { visible: !icon.what.fx || !pic.available; size: icon.size; path: icon.what.d || VirusLook.icons.folder; hue: icon.what.hue || "#2563EB" }
}
