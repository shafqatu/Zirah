import QtQuick
import Zirah.Ui
import "Icons.js" as Icons

// A picture choice in the scan settings: a small picture with its name under
// it, ringed in the accent when chosen (as the Control Panel's choices are).
// A tile that's switched on and off (Separate items) has a box in its corner.
Rectangle {
    id: tile
    property bool on: false
    property bool enabled: true
    property string label: ""
    property string sub: ""
    property bool checkable: false          // on and off by itself, with a box in the corner
    default property alias picture: pic.data
    signal clicked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    implicitHeight: col.implicitHeight + 14
    radius: c.radius
    opacity: enabled ? 1 : 0.45
    // Chosen: a wash of the accent (in Mono the card's own paper with a thick ring, so in Mono's
    // dark look the picture and its name stay white on black), so the picture still shows
    readonly property color wash: c.mono ? c.card : Qt.rgba(c.accent.r, c.accent.g, c.accent.b, t.style === "glass" && t.dark ? 0.22 : 0.12)
    color: on ? wash : (area.containsMouse && enabled ? c.sBg : c.card)
    border.width: on ? (c.mono ? 3 : 2) : 1
    border.color: on ? c.accent : c.divider
    Accessible.role: checkable ? Accessible.CheckBox : Accessible.RadioButton
    Accessible.name: label
    Accessible.checked: on

    Column {
        id: col
        anchors.centerIn: parent
        width: parent.width - 8
        spacing: 3
        Item {
            id: pic
            anchors.horizontalCenter: parent.horizontalCenter
            width: childrenRect.width
            height: childrenRect.height
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: 8
            text: tile.label
            color: tile.on && !tile.c.mono ? tile.c.accent : tile.c.text
            font.family: tile.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
        }
        Text {
            visible: tile.sub !== ""
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: tile.sub
            color: tile.c.muted
            font.family: tile.t.font; font.pixelSize: Theme.fs(10)
        }
    }
    Rectangle {
        visible: tile.checkable
        anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 6
        width: 14; height: 14; radius: tile.c.mono ? 0 : 3
        color: tile.on ? (tile.c.mono ? tile.c.text : tile.c.accent) : tile.c.card
        border.width: tile.on ? 0 : 1.5
        border.color: tile.c.muted
        PathIcon { visible: tile.on; anchors.centerIn: parent; size: 10; lineWidth: Icons.stroke(size); path: "M5 12l5 5 9-10"; color: tile.c.mono ? tile.c.card : "#FFFFFF" }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        enabled: tile.enabled
        cursorShape: Qt.PointingHandCursor
        onClicked: tile.clicked()
    }
}
