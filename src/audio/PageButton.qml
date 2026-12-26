import QtQuick
import Zirah.Ui
import Zirah.Audio

// A button on a page (Play, Shuffle, …): the accent for the main one, the
// theme's plain button for the others; an icon, a text, or both.
Rectangle {
    id: b
    property string text: ""
    property string icon: ""
    property string tip: ""              // what an icon alone does (More): its tip and its name
    property bool primary: false
    property bool enabled: true
    signal clicked()
    implicitWidth: row.implicitWidth + (text !== "" ? 30 : 18)
    implicitHeight: 30
    radius: Tokens.square ? 0 : 7
    opacity: enabled ? 1 : 0.45
    color: primary ? (mouse.containsMouse ? Qt.darker(Tokens.primaryBg, 1.08) : Tokens.primaryBg)
                   : (mouse.containsMouse ? Qt.darker(Tokens.secondaryBg, 1.04) : Tokens.secondaryBg)
    border.width: primary ? (Tokens.mono ? 2 : 0) : 1
    border.color: primary ? "#000000" : Tokens.secondaryBorder
    Accessible.role: Accessible.Button
    Accessible.name: text !== "" ? text : tip
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 7
        PathIcon {
            visible: b.icon !== ""
            anchors.verticalCenter: parent.verticalCenter
            size: 13; lineWidth: 2.3
            path: b.icon
            color: b.primary ? Tokens.primaryInk : Tokens.secondaryInk
        }
        Text {
            visible: b.text !== ""
            anchors.verticalCenter: parent.verticalCenter
            text: b.text
            color: b.primary ? Tokens.primaryInk : Tokens.secondaryInk
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: if (b.enabled) b.clicked() }
    HoverTip { target: b; hovered: b.text === "" && mouse.containsMouse; text: b.tip }
}
