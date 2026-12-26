import QtQuick
import Zirah.Ui

// A row of choices where one is picked (effects, dock position, text size…).
// options: strings, or { label, value } (a picture's label also a { name } for
// screen readers; a tip: { tip } words or the { command } it runs, whose menu
// name and keys the window's tipOf gives).
Rectangle {
    id: seg
    property var options: []
    property var current
    property int itemHeight: 26
    property real fontSize: 12           // real: pages ask for 12.5 (an int refused it, and the page failed to load)
    property bool enabled: true
    signal picked(var value)
    readonly property var c: Theme.c
    implicitWidth: row.implicitWidth + 4
    implicitHeight: itemHeight + 4
    radius: c.segRadius
    color: c.segBg
    border.width: c.segBorder === "transparent" ? 0 : 1
    border.color: c.segBorder
    opacity: enabled ? 1 : 0.5
    Accessible.role: Accessible.PageTabList

    Row {
        id: row
        x: 2; y: 2
        Repeater {
            model: seg.options
            delegate: Rectangle {
                id: choice
                required property var modelData
                readonly property string label: typeof modelData === "string" ? modelData : modelData.label
                readonly property var value: typeof modelData === "string" ? modelData : modelData.value
                readonly property bool on: value === seg.current
                readonly property string tip: typeof modelData === "string" ? "" : modelData.tip || ""
                readonly property string command: typeof modelData === "string" ? "" : modelData.command || ""
                width: text.implicitWidth + 24
                height: seg.itemHeight
                radius: seg.c.segRadius
                color: on ? seg.c.segSelBg : (mouse.containsMouse && seg.enabled ? seg.c.hover : "transparent")
                border.width: on && Theme.t.bevel ? 1 : 0
                border.color: seg.c.segBorder
                Accessible.role: Accessible.RadioButton
                Accessible.name: typeof modelData !== "string" && modelData.name ? modelData.name : label
                Accessible.checked: on
                Text {
                    id: text
                    anchors.centerIn: parent
                    text: choice.label
                    color: choice.on ? seg.c.segSelText : seg.c.segText
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(seg.fontSize); font.weight: Font.Medium
                }
                MouseArea {
                    id: mouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: seg.enabled
                    onClicked: if (!choice.on) seg.picked(choice.value)
                }
                HoverTip { target: choice; hovered: mouse.containsMouse; command: choice.command; text: choice.tip }
            }
        }
    }
}
