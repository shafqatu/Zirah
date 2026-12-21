import QtQuick
import Zirah.Ui

// The tool bar's first item: the tool (or its brush) and a menu of choices
Item {
    id: chip
    property string path: ""
    property string label: ""
    property bool menu: true            // a chevron, and a click opens choices
    signal clicked()
    implicitWidth: row.implicitWidth + 18
    implicitHeight: 30
    Accessible.role: menu ? Accessible.ButtonMenu : Accessible.StaticText
    Accessible.name: label

    Rectangle {
        anchors.fill: parent
        radius: Tokens.ir
        color: mouse.containsMouse && chip.menu ? Qt.darker(Tokens.iconBg, Tokens.dark ? 0.8 : 1.06) : Tokens.iconBg
        border.width: Tokens.mono ? 1 : 0
        border.color: Tokens.iconRing
    }
    Row {
        id: row
        x: 9; anchors.verticalCenter: parent.verticalCenter
        spacing: 7
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 1.9; path: chip.path; color: Tokens.text }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: chip.label
            color: Tokens.text; font.family: Tokens.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
        }
        PathIcon { visible: chip.menu; anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.2; path: "M6 9l6 6 6-6"; color: Tokens.text }
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; enabled: chip.menu; onClicked: chip.clicked() }
}
