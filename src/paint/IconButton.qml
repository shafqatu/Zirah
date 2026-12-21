import QtQuick
import Zirah.Ui

// A small icon button (the tool bar's New, Open, Save, Undo, Redo; the layer tools)
Item {
    id: btn
    property string path: ""
    property string label: ""
    property int iconSize: 17
    property real lineWidth: 1.8
    property color color: Tokens.text
    property bool enabled: true
    signal clicked()
    implicitWidth: 28; implicitHeight: 30
    opacity: enabled ? 1 : 0.4
    Accessible.role: Accessible.Button
    Accessible.name: label
    activeFocusOnTab: enabled
    Keys.onSpacePressed: if (enabled) clicked()

    Rectangle {
        anchors.fill: parent
        radius: Tokens.ir
        color: mouse.pressed ? Qt.darker(Tokens.hover, 1.4) : mouse.containsMouse && btn.enabled ? Tokens.hover : "transparent"
    }
    Rectangle {
        visible: btn.activeFocus
        anchors.fill: parent; radius: Tokens.ir
        color: "transparent"; border.width: 2; border.color: Tokens.acc
    }
    PathIcon { anchors.centerIn: parent; size: btn.iconSize; lineWidth: btn.lineWidth; path: btn.path; color: btn.color }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; enabled: btn.enabled; onClicked: btn.clicked() }
}
