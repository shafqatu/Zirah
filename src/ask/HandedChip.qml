import QtQuick
import Zirah.Ui

// One thing handed to the assistant, as a chip: its sign (text or a file),
// its name and size, and an × to take it back before asking.
Rectangle {
    id: chip
    property var item: ({})               // {kind, label, size, bytes, cut}
    property bool removable: true
    signal removed()
    readonly property string sizeWords: item.kind === "file" && item.bytes !== undefined ? Ask.bytes(item.bytes) : Ask.chars(item.size || 0)
    implicitWidth: row.implicitWidth + 14 + (removable ? 2 : 0)
    implicitHeight: 24
    radius: Look.pillR
    color: Look.tile
    border.width: 1
    border.color: Look.aiLine
    Accessible.role: Accessible.StaticText
    Accessible.name: (item.label || "") + ", " + sizeWords
    Row {
        id: row
        x: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 6
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2; color: Look.aiInk; path: chip.item.kind === "file" ? Look.icons.file : Look.icons.text }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: chip.item.label || ""
            color: Look.ink
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
            elide: Text.ElideMiddle
            width: Math.min(implicitWidth, 220)
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: chip.sizeWords + (chip.item.cut ? " · " + qsTr("cut") : "")
            color: Look.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Item {
            visible: chip.removable
            width: 16; height: 16
            anchors.verticalCenter: parent.verticalCenter
            Rectangle { anchors.fill: parent; radius: Look.square ? 0 : 8; color: xMouse.containsMouse ? Look.hover : "transparent" }
            PathIcon { anchors.centerIn: parent; size: 11; lineWidth: 2.4; color: Look.muted; path: Look.icons.x }
            MouseArea {
                id: xMouse
                anchors.fill: parent; anchors.margins: -3
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Take back %1").arg(chip.item.label || "")
                onClicked: chip.removed()
            }
        }
    }
}
