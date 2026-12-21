import QtQuick
import Zirah.Ui
import "Paint.js" as Paint

// One choice of a few, as a tile with a ring when picked (the boards' tiles:
// the kill switch's Never / If this VPN drops / Always, a hotspot's band, a
// network's Guess for me / Metered / Not metered). A radio dot, or an icon,
// beside the words; a picture above them when the tile has one.
Rectangle {
    id: tile
    property string title
    property string sub
    property bool on: false
    property bool radio: true
    property string icon: ""
    property bool enabled: true
    default property alias picture: pic.data
    signal clicked()
    readonly property var c: Theme.c
    readonly property var t: Theme.t
    readonly property bool hasPicture: pic.children.length > 0
    readonly property color ink: c.mono ? c.text : on ? c.accent : c.muted
    implicitHeight: col.implicitHeight + 20
    radius: c.square ? 0 : 9
    color: c.mono ? c.bg : on ? Paint.alpha(c.accent, t.dark ? 0.16 : 0.07) : mouse.containsMouse && enabled ? Paint.alpha(c.text, 0.03) : c.card
    border.width: on ? 2 : 1
    border.color: c.mono ? c.text : on ? c.accent : c.cardBorder
    opacity: enabled ? 1 : 0.55
    Accessible.role: Accessible.RadioButton
    Accessible.name: title
    Accessible.checked: on
    activeFocusOnTab: enabled
    Keys.onSpacePressed: if (enabled) clicked()

    Column {
        id: col
        x: 12; y: 10
        width: parent.width - 24
        spacing: 6
        Item {
            id: pic
            visible: tile.hasPicture
            width: parent.width
            height: childrenRect.height
        }
        Row {
            width: parent.width
            spacing: 10
            // The radio dot, or the tile's icon
            Rectangle {
                visible: tile.radio && tile.icon === ""
                y: 1
                width: 16; height: 16; radius: tile.c.square ? 0 : 8
                color: tile.c.mono ? tile.c.bg : tile.c.card
                border.width: tile.on ? 5 : 1.5
                border.color: tile.c.mono ? tile.c.text : tile.on ? tile.c.accent : tile.c.fieldBorder
            }
            PathIcon {
                visible: tile.icon !== ""
                y: 1
                size: 20; lineWidth: 2
                color: tile.ink
                path: tile.icon
            }
            Column {
                width: parent.width - (tile.radio || tile.icon !== "" ? 30 : 0)
                spacing: 2
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: tile.title
                    color: tile.c.text
                    font.family: tile.t.font; font.pixelSize: Theme.fs(13); font.weight: tile.on ? Font.DemiBold : Font.Medium
                }
                Text {
                    visible: tile.sub !== ""
                    width: parent.width; wrapMode: Text.Wrap
                    text: tile.sub
                    color: tile.c.muted
                    font.family: tile.t.font; font.pixelSize: Theme.fs(11.5)
                    lineHeight: 1.1
                }
            }
        }
    }
    // The keyboard's place
    Rectangle {
        visible: tile.activeFocus
        anchors.fill: parent; anchors.margins: -3
        radius: tile.radius + 3
        color: "transparent"; border.width: 2; border.color: tile.c.accent
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; enabled: tile.enabled; cursorShape: Qt.PointingHandCursor; onClicked: tile.clicked() }
}
