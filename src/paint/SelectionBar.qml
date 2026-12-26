import QtQuick
import Zirah.Ui
import Zirah.Paint
import "PaintIcons.js" as Icons

// What can be done with the selection, on the picture beside it
Item {
    id: bar
    property bool highlightFirst: false     // the design shows Copy as if pointed at
    signal action(string id)
    implicitWidth: row.implicitWidth + 6
    implicitHeight: 32
    Accessible.role: Accessible.ToolBar
    Accessible.name: qsTr("Selection")

    Repeater {
        model: Tokens.square ? 0 : 3
        delegate: Rectangle {
            required property int index
            x: -index; y: 2 + index * 2
            width: bar.width + 2 * index; height: bar.height + index
            radius: Tokens.ir + index
            color: Qt.rgba(0, 0, 0, Tokens.dark ? 0.14 : 0.06)
        }
    }
    Rectangle {
        visible: Tokens.square
        x: 3; y: 3; width: parent.width; height: parent.height
        color: Tokens.mono ? Tokens.ink : Qt.rgba(0, 0, 0, 0.35)
    }
    Rectangle {
        anchors.fill: parent
        radius: Tokens.ir
        color: Tokens.pop
        border.width: 1; border.color: Tokens.popBorder
    }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }
    Row {
        id: row
        x: 3; anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        Repeater {
            model: [
                { id: "copy", label: qsTr("Copy"), path: Icons.copy },
                { id: "cut", label: qsTr("Cut"), path: Icons.scissors },
                { id: "fill", label: qsTr("Fill"), path: Icons.fill },
                { id: "clear", label: qsTr("Clear"), path: Icons.trash },
                { id: "invert", label: qsTr("Everything else"), path: Icons.invert },
                { id: "transform", label: qsTr("Turn or resize"), path: Icons.move }
            ]
            delegate: Item {
                id: item
                required property var modelData
                required property int index
                readonly property string command: modelData.id   // (the window's list has them all)
                readonly property bool lit: mouse.containsMouse || (bar.highlightFirst && index === 0)
                width: inner.implicitWidth + 16; height: 26
                Accessible.role: Accessible.Button
                Accessible.name: modelData.label
                Rectangle {
                    anchors.fill: parent
                    radius: Tokens.boxR
                    color: item.lit ? (Tokens.mono ? Tokens.ink : Tokens.dark ? Qt.rgba(1, 1, 1, 0.14) : Tokens.accSoft) : "transparent"
                }
                Row {
                    id: inner
                    anchors.centerIn: parent
                    spacing: 5
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2; path: item.modelData.path; color: item.lit && Tokens.mono ? Tokens.paper : Tokens.popText }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: item.modelData.label
                        color: item.lit && Tokens.mono ? Tokens.paper : Tokens.popText
                        font.family: Tokens.font; font.pixelSize: Theme.fs(12)
                    }
                }
                MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: bar.action(item.modelData.id) }
                // Its key (Fill has none)
                HoverTip { target: item; hovered: mouse.containsMouse && item.command !== "fill"; command: item.command; text: item.modelData.label }
            }
        }
    }
}
