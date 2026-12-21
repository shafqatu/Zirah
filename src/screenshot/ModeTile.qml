import QtQuick
import Zirah.Ui

// One of the capture bar's choices (Area, Window, Screen…): a line icon over
// its name, the chosen one lifted like a segmented control's selection.
Item {
    id: tile
    property string mode: ""
    property string label: ""
    property string icon: ""
    property bool on: false
    property bool dot: false          // Record's red dot
    property bool enabled: true
    signal picked()
    readonly property var t: Theme.t
    implicitWidth: 62
    implicitHeight: 50
    opacity: enabled ? 1 : 0.45
    Accessible.role: Accessible.RadioButton
    Accessible.name: label
    Accessible.checked: on

    // The design's lift under the chosen tile
    Rectangle {
        visible: tile.on && !tile.t.bevel && !tile.t.hardShadow
        anchors.fill: face
        anchors.topMargin: 1; anchors.bottomMargin: -1
        radius: face.radius
        color: Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.16)
    }
    Rectangle {
        id: face
        anchors.fill: parent
        radius: Look.segItemR
        color: tile.on ? tile.t.segSelBg : (mouse.containsMouse && tile.enabled ? tile.t.hover : "transparent")
        border.width: tile.on && tile.t.bevel ? 1 : 0
        border.color: tile.t.segBorder
        // Bevel on the chosen tile in the classic themes
        Item {
            visible: tile.on && tile.t.bevel
            anchors.fill: parent; anchors.margins: 1
            Rectangle { anchors { left: parent.left; right: parent.right; top: parent.top } height: 1; color: tile.t.bevelLight }
            Rectangle { anchors { left: parent.left; top: parent.top; bottom: parent.bottom } width: 1; color: tile.t.bevelLight }
            Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: tile.t.bevelDark }
            Rectangle { anchors { right: parent.right; top: parent.top; bottom: parent.bottom } width: 1; color: tile.t.bevelDark }
        }
    }
    readonly property color fg: on ? t.segSelText : t.segText
    Column {
        anchors.centerIn: parent
        spacing: 4
        Item {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 20; height: 20
            PathIcon { anchors.fill: parent; size: 20; lineWidth: 1.9; path: tile.icon; color: tile.fg }
            Rectangle {
                visible: tile.dot
                anchors.centerIn: parent
                width: 6; height: 6; radius: 3
                color: Look.recDot
            }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: tile.label
            color: tile.fg
            font.family: tile.t.font
            font.pixelSize: Theme.fs(11)
            font.weight: Font.Medium
        }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: tile.enabled
        onClicked: tile.picked()
    }
}
