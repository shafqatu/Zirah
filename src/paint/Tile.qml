import QtQuick
import Zirah.Ui

// A choice shown as a picture with its name (brushes, blend modes, filters,
// sizes): a ring and a soft wash when chosen, as the Control Panel draws them
Item {
    id: tile
    property bool on: false
    property string label: ""
    property real padding: 6
    property alias content: inner.data
    property bool showLabel: true
    property string command: ""          // the id it runs in the window's list: the tip names it and its key
    property real labelSize: 11
    signal clicked()
    readonly property color nameColor: on ? Tokens.acc : Tokens.text
    implicitWidth: inner.childrenRect.width + 2 * padding
    implicitHeight: col.implicitHeight + 2 * padding
    Accessible.role: Accessible.RadioButton
    Accessible.name: label
    Accessible.checked: on
    activeFocusOnTab: true
    Keys.onSpacePressed: clicked()

    // The glow around a chosen tile (not in the classic and one-bit themes)
    Rectangle {
        visible: tile.on && !Tokens.mono && !Tokens.classic
        anchors.fill: parent; anchors.margins: -3
        radius: Tokens.tileR + 3
        color: Tokens.hiShadow
    }
    Rectangle {
        anchors.fill: parent
        radius: Tokens.tileR
        color: tile.on ? Tokens.accSoft : (mouse.containsMouse ? Qt.tint(Tokens.tile, Tokens.hover) : Tokens.tile)
        border.width: tile.on ? 2 : 1
        border.color: tile.on ? Tokens.ring : Tokens.ringOff
    }
    Rectangle {
        visible: tile.activeFocus && !tile.on
        anchors.fill: parent; anchors.margins: -2; radius: Tokens.tileR + 2
        color: "transparent"; border.width: 2; border.color: Tokens.acc
    }
    Column {
        id: col
        x: tile.padding; y: tile.padding
        width: parent.width - 2 * tile.padding
        spacing: 3
        Item {
            id: inner
            width: parent.width
            height: childrenRect.height
        }
        Text {
            visible: tile.showLabel
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: tile.label
            color: tile.nameColor
            font.family: Tokens.font; font.pixelSize: Theme.fs(tile.labelSize); font.weight: Font.DemiBold
            lineHeight: 0.95
        }
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: tile.clicked() }
    // A tool's tile: its name and key
    HoverTip { target: tile; hovered: tile.command !== "" && mouse.containsMouse; command: tile.command; text: tile.label }
}
