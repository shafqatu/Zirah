import QtQuick
import Zirah.Ui
import Zirah.Shell

// A card to pick, one of a row (the Lend sheet's kinds and times): picked has the
// accent's tint and a 2-pixel accent edge (Mono: ink, and a hard shadow)
Item {
    id: choice
    property bool picked: false
    property real padX: 12
    property real padY: 12
    property string name: ""
    default property alias content: inner.data
    readonly property alias inner: inner
    signal clicked()
    Accessible.role: Accessible.RadioButton
    Accessible.name: name
    Accessible.checked: picked
    Accessible.onPressAction: clicked()
    activeFocusOnTab: true
    Keys.onSpacePressed: clicked()
    Keys.onReturnPressed: clicked()

    Rectangle {
        visible: LendLook.mono && choice.picked
        x: 3; y: 3; width: parent.width; height: parent.height
        radius: back.radius
        color: LendLook.pen
    }
    Rectangle {
        id: back
        anchors.fill: parent
        radius: LendLook.radius
        color: choice.picked ? LendLook.pickedBg : Theme.c.card
        border.width: choice.picked || choice.activeFocus ? 2 : 1
        border.color: choice.picked ? LendLook.pickedBorder : choice.activeFocus ? Theme.c.accent : Theme.c.cardBorder
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            visible: mouse.containsMouse && !choice.picked
            color: Theme.c.hover ?? "transparent"
        }
    }
    Item {
        id: inner
        x: choice.padX; y: choice.padY
        width: choice.width - 2 * choice.padX
        height: choice.height - 2 * choice.padY
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: choice.clicked()
    }
}
