import QtQuick
import Zirah.Ui

// A Control Panel item's icon: its illustrated picture in the current theme,
// or, where those aren't installed, its line drawing on a themed tile.
Item {
    id: tile
    property var item: null          // an entry of Items.items
    property int size: 48
    // Items that share a drawing with a Zirah app (a page inside a page has its line drawing)
    readonly property string iconId: item && item.id.indexOf("/") < 0 ? (({ sharing: "cast", tasks: "taskmanager", disks: "diskusage" })[item.id] || item.id) : ""
    width: size; height: size
    FxIcon { id: picture; anchors.fill: parent; size: tile.size; iconId: tile.iconId }
    IconTile {
        visible: !picture.available
        size: tile.size
        path: tile.item ? tile.item.d : ""
        fg: tile.item ? tile.item.fg : "#334155"
        bg: tile.item ? tile.item.bg : "#F1F5F9"
    }
}
