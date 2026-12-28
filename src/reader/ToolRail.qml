import QtQuick
import Zirah.Ui
import "Icons.js" as Icons

// The markup tools, down the side of the page (the design's rail). The
// chosen one is filled with the accent.
Rectangle {
    id: rail
    required property var win
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    implicitWidth: 46
    color: "transparent"
    Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: rail.c.divider }
    Accessible.role: Accessible.ToolBar
    Accessible.name: qsTr("Tools")

    Flickable {
        anchors.fill: parent
        anchors.rightMargin: 1
        contentHeight: col.height + 16
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height
        clip: contentHeight > height      // (clipping would cut off the tool names)
        Column {
            id: col
            x: 5; y: 8
            spacing: 3
            Repeater {
                model: Icons.tools
                delegate: Item {
                    id: slot
                    required property var modelData
                    width: 34
                    height: modelData.sep ? 9 : 34
                    Rectangle {
                        visible: !!slot.modelData.sep
                        anchors.centerIn: parent
                        width: 22; height: 1
                        color: rail.c.divider
                    }
                    ToolButton {
                        // Strikethrough's S is a letter: the right way round in Urdu too
                        property bool upright: slot.modelData.id === "strike"
                        visible: !slot.modelData.sep
                        anchors.fill: parent
                        icon: slot.modelData.icon || ""
                        tip: rail.win.toolName(slot.modelData.id || "")
                        strongOn: true
                        on: rail.win.tool === slot.modelData.id
                        onClicked: rail.win.chooseTool(slot.modelData.id)
                    }
                }
            }
        }
    }
}
