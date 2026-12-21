import QtQuick
import Zirah.Ui
import "DrawIcons.js" as Icons

// The drawing tools down the left side, as the screenshot editor's design
// draws them: a sidebar-coloured column, lines between the groups. tools is
// [{ id, key, sep }] (the screenshot editor's set by default); the
// whiteboard can pass its own.
Item {
    id: rail
    property var tools: Icons.screenshotTools
    property string current: "select"
    property bool enabled: true
    property real radius: 0                     // bottom-left corner, as the window's
    signal picked(string id)
    readonly property var t: Theme.t
    readonly property bool solid: Theme.level === "Basic" || t.style === "glass"
    implicitWidth: 56

    // The tools' names, for tips and messages
    function nameOf(id) {
        const names = {
            select: qsTr("Select"), crop: qsTr("Crop"), arrow: qsTr("Arrow"), line: qsTr("Line"), rect: qsTr("Box"),
            ellipse: qsTr("Ellipse"), triangle: qsTr("Triangle"), diamond: qsTr("Diamond"), pen: qsTr("Pen"),
            highlighter: qsTr("Highlighter"), text: qsTr("Text"), step: qsTr("Numbered step"), blur: qsTr("Blur"),
            pixelate: qsTr("Pixelate"), spotlight: qsTr("Spotlight"), magnify: qsTr("Magnify"), pan: qsTr("Move the view")
        }
        return names[id] || id
    }

    Item {
        anchors.fill: parent
        clip: true
        Rectangle {
            id: fillRect
            width: parent.width + rail.radius + 1
            height: parent.height
            radius: rail.radius
            readonly property color flat: rail.solid ? rail.t.sideSolid : rail.t.sideBg
            gradient: Gradient {
                GradientStop { position: 0; color: rail.t.sideGrad.length === 2 ? rail.t.sideGrad[0] : fillRect.flat }
                GradientStop { position: 1; color: rail.t.sideGrad.length === 2 ? rail.t.sideGrad[1] : fillRect.flat }
            }
        }
    }
    Rectangle { anchors.right: parent.right; width: rail.t.sideBorderWidth; height: parent.height; color: rail.t.sideBorder }

    Flickable {
        anchors.fill: parent
        anchors.rightMargin: rail.t.sideBorderWidth
        contentHeight: col.height + 16
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height
        clip: contentHeight > height     // (clipping would cut off the tips)
        opacity: rail.enabled ? 1 : 0.45
        Column {
            id: col
            y: 8
            width: parent.width
            spacing: 2
            Accessible.role: Accessible.ToolBar
            Accessible.name: qsTr("Tools")
            Repeater {
                model: rail.tools
                delegate: Column {
                    id: slot
                    required property var modelData
                    anchors.horizontalCenter: parent ? parent.horizontalCenter : undefined
                    spacing: 0
                    Item {
                        visible: !!slot.modelData.sep
                        width: 40; height: 9
                        Rectangle {
                            anchors.centerIn: parent
                            width: 28; height: 1
                            // (Glass's rail is dark, its divider is for light pages)
                            color: rail.t.style === "glass" && !rail.t.night ? Qt.rgba(1, 1, 1, 0.3) : rail.t.divider
                        }
                    }
                    RailButton {
                        icon: Icons.icons[slot.modelData.id] || ""
                        tip: rail.nameOf(slot.modelData.id)
                        key: slot.modelData.key || ""
                        on: rail.current === slot.modelData.id
                        enabled: rail.enabled
                        onClicked: if (rail.enabled) rail.picked(slot.modelData.id)
                    }
                }
            }
        }
    }
}
