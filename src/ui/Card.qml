import QtQuick
import Zirah.Ui

// A card on an app's page (Control Panel, Task Manager…): rows and sections
// stack inside it, edge to edge, each drawing its own divider.
Rectangle {
    id: card
    default property alias content: column.data
    property alias spacing: column.spacing
    property real padding: 0
    readonly property var c: Theme.c
    implicitHeight: column.implicitHeight + 2 * padding
    radius: c.radius
    color: c.card
    border.width: 1
    border.color: c.cardBorder
    Column {
        id: column
        x: card.padding; y: card.padding
        width: card.width - 2 * card.padding
    }
}
