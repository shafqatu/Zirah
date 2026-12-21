import QtQuick
import Zirah.Ui

// A segmented row whose choices share the width (the design's Style card
// rows: Sketchy | Normal, Thin | Medium | Bold…). options: [{ label, value, font? }]
Rectangle {
    id: seg
    property var options: []
    property var current
    property bool enabled: true
    property int cellHeight: 24
    signal picked(var value)
    readonly property var c: Theme.c
    implicitHeight: cellHeight + 4
    implicitWidth: 180
    radius: Tokens.square ? 0 : 7
    color: Tokens.dark ? c.segBg : (Tokens.glass ? Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.07) : c.segBg)
    border.width: c.segBorder === "transparent" || (Tokens.glass && !Tokens.dark) ? 0 : 1
    border.color: c.segBorder
    opacity: enabled ? 1 : 0.45
    Accessible.role: Accessible.PageTabList

    Row {
        x: 2; y: 2
        spacing: 2
        Repeater {
            id: cells
            model: seg.options
            delegate: Rectangle {
                id: cell
                required property var modelData
                required property int index
                readonly property bool on: modelData.value === seg.current
                width: (seg.width - 4 - 2 * (cells.count - 1)) / Math.max(1, cells.count)
                height: seg.cellHeight
                radius: seg.radius
                color: on ? (Tokens.glass && !Tokens.dark ? "#FFFFFF" : seg.c.segSelBg)
                          : (mouse.containsMouse && seg.enabled ? Tokens.hover : "transparent")
                border.width: on && Theme.t.bevel ? 1 : 0
                border.color: seg.c.segBorder
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.label
                Accessible.checked: on
                Text {
                    anchors.centerIn: parent
                    width: parent.width - 4
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                    text: cell.modelData.label
                    color: cell.on ? (Tokens.glass && !Tokens.dark ? "#0F172A" : seg.c.segSelText) : (Tokens.glass && !Tokens.dark ? "#334155" : seg.c.segText)
                    font.family: cell.modelData.font || Theme.t.font
                    font.pixelSize: cell.modelData.font ? Theme.fs(16) : Theme.fs(12)
                    font.weight: cell.modelData.font ? Font.DemiBold : Font.Medium
                }
                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: seg.enabled
                    onClicked: if (!cell.on) seg.picked(cell.modelData.value)
                }
            }
        }
    }
}
