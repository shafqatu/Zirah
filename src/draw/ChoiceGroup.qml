import QtQuick
import Zirah.Ui
import "DrawIcons.js" as Icons

// A small segmented group of drawn choices, in the design's look (the
// width picker's 30 × 26 cells on the segment colour). What each cell shows
// depends on `kind`: "width" (a bar as thick as the pen), "fill" (an empty,
// tinted or filled square) or "style" (a clean or hand-drawn box).
Rectangle {
    id: group
    property string kind: "width"
    property var options: []            // [{ value, name }]
    property var current
    property bool enabled: true
    signal picked(var value)
    readonly property var c: Theme.c
    readonly property var t: Theme.t
    implicitWidth: cells.implicitWidth + 4
    implicitHeight: 30
    radius: c.square ? 0 : 6
    color: c.segBg
    border.width: c.segBorder === "transparent" ? 0 : 1
    border.color: c.segBorder
    opacity: enabled ? 1 : 0.45

    Row {
        id: cells
        x: 2; y: 2
        spacing: 2
        Repeater {
            model: group.options
            delegate: Rectangle {
                id: cell
                required property var modelData
                readonly property bool on: group.current === modelData.value
                readonly property color ink: on ? group.c.segSelText : group.c.segText
                width: 30; height: 26
                radius: group.c.square ? 0 : 5
                color: on ? group.c.segSelBg : (mouse.containsMouse && group.enabled ? group.c.hover : "transparent")
                border.width: on && group.t.bevel ? 1 : 0
                border.color: group.c.segBorder
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.name
                Accessible.checked: on

                // Width: a bar as thick as the pen
                Rectangle {
                    visible: group.kind === "width"
                    anchors.centerIn: parent
                    width: 16
                    height: Math.min(9, cell.modelData.value)
                    radius: group.c.square ? 0 : Math.min(3, height / 2)
                    color: cell.ink
                }
                // Fill: empty, tinted, solid
                Rectangle {
                    visible: group.kind === "fill"
                    anchors.centerIn: parent
                    width: 16; height: 13
                    radius: group.c.square ? 0 : 2
                    color: cell.modelData.value === "solid" ? cell.ink
                         : (cell.modelData.value === "semi" ? Qt.rgba(cell.ink.r, cell.ink.g, cell.ink.b, 0.35) : "transparent")
                    border.width: 2
                    border.color: cell.ink
                }
                // Style: clean or hand-drawn
                PathIcon {
                    visible: group.kind === "style"
                    anchors.centerIn: parent
                    size: 18
                    lineWidth: 2
                    path: Icons.icons[cell.modelData.value] || ""
                    color: cell.ink
                }
                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: group.enabled
                    onClicked: if (!cell.on) group.picked(cell.modelData.value)
                }
                // Its name, after a moment
                Glass {
                    kind: "menu"
                    visible: mouse.containsMouse && tipTimer.done
                    z: 50
                    x: (parent.width - width) / 2; y: parent.height + 8
                    width: tipText.implicitWidth + 16; height: tipText.implicitHeight + 8
                    Text {
                        id: tipText
                        anchors.centerIn: parent
                        text: cell.modelData.name
                        color: group.t.text; font.family: group.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                Timer {
                    id: tipTimer
                    property bool done: false
                    interval: 600
                    running: mouse.containsMouse
                    onRunningChanged: if (!running) done = false
                    onTriggered: done = true
                }
            }
        }
    }
}
