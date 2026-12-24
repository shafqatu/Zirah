import QtQuick
import Zirah.Ui
import Zirah.Shell

// A card inside a Lend sheet, in the look's card style; its content in a column
Rectangle {
    id: card
    default property alias content: column.data
    property alias spacing: column.spacing
    property real padX: 14
    property real padY: 12
    readonly property alias inner: column
    radius: LendLook.radius
    color: Theme.c.card
    border.width: 1
    border.color: Theme.c.cardBorder
    implicitHeight: column.implicitHeight + 2 * padY
    // (the classic looks' light inner edge)
    Rectangle {
        visible: LendLook.classic
        x: 1; y: 1; width: parent.width - 2; height: 1
        color: Theme.t.bevelLight
    }
    Rectangle {
        visible: LendLook.classic
        x: 1; y: 1; width: 1; height: parent.height - 2
        color: Theme.t.bevelLight
    }
    Column {
        id: column
        x: card.padX; y: card.padY
        width: card.width - 2 * card.padX
        spacing: 10
    }
}
