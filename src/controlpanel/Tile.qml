import QtQuick
import Zirah.Ui

// A Control Panel item's icon: its illustrated picture in the current theme,
// or, where those aren't installed, its line drawing on a themed tile.
// Zirah Doctor shows the app's own icon, the doctor on his tile.
Item {
    id: tile
    property var item: null          // an entry of Items.items
    property int size: 48
    // Items that share a drawing with a Zirah app (a page inside a page has its line drawing)
    readonly property string iconId: item && item.id.indexOf("/") < 0 ? (({ sharing: "cast", tasks: "taskmanager", disks: "diskusage", phones: "phone" })[item.id] || item.id) : ""
    readonly property bool isDoctor: !!item && item.id === "doctor"
    width: size; height: size
    DoctorIcon { id: doctor; visible: tile.isDoctor && available; wanted: tile.isDoctor; size: tile.size }
    FxIcon { id: picture; visible: !doctor.visible; anchors.fill: parent; size: tile.size; iconId: tile.isDoctor ? "" : tile.iconId }
    IconTile {
        visible: !picture.available && !doctor.visible
        size: tile.size
        path: tile.item ? tile.item.d : ""
        fg: tile.item ? tile.item.fg : "#334155"
        bg: tile.item ? tile.item.bg : "#F1F5F9"
    }
}
