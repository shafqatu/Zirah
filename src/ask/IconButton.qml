import QtQuick
import Zirah.Ui

// A small square button with a line icon (the title bar's History and New,
// the field's paper clip), with its words for screen readers and as a tip.
Item {
    id: button
    property string icon: ""
    property string tip: ""
    property string label: ""            // words beside the icon, when wanted
    property color color: Look.ink
    property bool active: false
    property bool enabled: true
    property int iconSize: 16
    signal clicked()
    implicitWidth: label === "" ? 30 : row.implicitWidth + 18
    implicitHeight: 30
    opacity: enabled ? 1 : 0.4
    Accessible.role: Accessible.Button
    Accessible.name: tip || label
    activeFocusOnTab: enabled
    Keys.onSpacePressed: clicked()
    Keys.onReturnPressed: clicked()

    Rectangle {
        anchors.fill: parent
        radius: Look.square ? 0 : 7
        color: button.active ? (Look.mono ? "transparent" : Qt.alpha(Look.ink, 0.1)) : (mouse.containsMouse ? Look.hover : "transparent")
        border.width: Look.mono && (button.active || mouse.containsMouse) ? 1 : 0
        border.color: Look.ink
    }
    Rectangle {   // keyboard focus
        visible: button.activeFocus
        anchors.fill: parent; anchors.margins: -2
        radius: Look.square ? 0 : 9
        color: "transparent"; border.width: 2; border.color: Look.accent
    }
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 6
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: button.iconSize; lineWidth: 2; color: button.color; path: button.icon }
        Text {
            visible: button.label !== ""
            anchors.verticalCenter: parent.verticalCenter
            text: button.label; color: button.color
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
        }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: button.enabled
        cursorShape: Qt.PointingHandCursor
        onClicked: button.clicked()
    }
    // Its words after a short hover (src/ui/HoverTip.qml)
    HoverTip { target: button; hovered: mouse.containsMouse; text: button.tip }
}
