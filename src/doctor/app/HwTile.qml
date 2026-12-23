import QtQuick
import Zirah.Ui

// One test on the repair shop's Hardware page (board LendDesktop): its mark,
// its name and icon, what it found in big words, the line under it, and
// whatever the test draws below (a bar, the keyboard). A click starts it.
Rectangle {
    id: tile
    property string tone: "none"        // ok warn bad info none now
    property string title: ""
    property string icon: ""
    property string value: ""
    property string text: ""
    property bool busy: false
    default property alias extra: extraColumn.data
    signal activated()
    readonly property bool hovered: tileMouse.containsMouse
    // Tiles side by side are as tall as the tallest
    property real minHeight: 0
    readonly property real natural: inner.height + 22
    height: Math.max(minHeight, natural)
    radius: DoctorLook.cardR
    color: DoctorLook.mono ? DoctorLook.paper
         : hovered || activeFocus ? DoctorLook.mix(DoctorLook.card, DoctorLook.text, DoctorLook.dk ? 0.06 : 0.03) : DoctorLook.card
    border.width: activeFocus ? 2 : 1
    border.color: activeFocus ? DoctorLook.accent : DoctorLook.mono ? DoctorLook.ink : DoctorLook.cardBorder
    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: title + ": " + value + ". " + text
    Keys.onReturnPressed: activated()
    Keys.onSpacePressed: activated()
    MouseArea {
        id: tileMouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: tile.activated()
    }
    Column {
        id: inner
        x: 12; y: 11
        width: tile.width - 24
        spacing: 4
        Item {
            width: parent.width
            height: 22
            StatusIcon { id: mark; size: 22; tone: tile.busy ? "now" : tile.tone }
            Text {
                x: mark.width + 8
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - 24
                text: tile.title
                elide: Text.ElideRight
                color: DoctorLook.text
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold
            }
            PathIcon {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                size: 16; lineWidth: 1.8
                path: tile.icon
                color: DoctorLook.muted
            }
        }
        Text {
            width: parent.width
            text: tile.value
            wrapMode: Text.Wrap
            color: DoctorLook.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold
        }
        Text {
            visible: text !== ""
            width: parent.width
            text: tile.text
            wrapMode: Text.Wrap
            color: DoctorLook.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); lineHeight: 1.1
        }
        Column {
            id: extraColumn
            width: parent.width
            spacing: 6
            topPadding: children.length > 0 ? 2 : 0
        }
    }
}
