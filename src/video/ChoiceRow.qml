import QtQuick
import Zirah.Ui
import Zirah.Video

// A row of choices filling the panel's width, one picked (Bottom · Higher ·
// Top, 0° · 90° …). options: [{label, value}] or strings.
Row {
    id: cr
    property var options: []
    property var current
    property real itemHeight: 28
    property bool multi: false          // each one on or off by itself (`current` is then a list)
    property real fontSize: options.length > 4 ? 11 : 12
    signal picked(var value)
    width: parent ? parent.width : 200
    spacing: 5
    Repeater {
        model: cr.options
        delegate: Rectangle {
            id: chip
            required property var modelData
            readonly property var value: typeof modelData === "string" ? modelData : modelData.value
            readonly property string label: typeof modelData === "string" ? modelData : modelData.label
            readonly property bool on: cr.multi ? (cr.current || []).indexOf(value) >= 0 : value === cr.current
            width: (cr.width - cr.spacing * (cr.options.length - 1)) / Math.max(1, cr.options.length)
            height: cr.itemHeight
            radius: Tokens.smallR
            color: on ? (Tokens.mono ? "#000000" : Tokens.sideAccentSoft) : (mouse.containsMouse ? Theme.t.sideHover : Tokens.sideCard)
            border.width: 1
            border.color: on ? Tokens.sideAccent : Tokens.sideCardBorder
            Text {
                anchors.centerIn: parent
                width: parent.width - 6
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: chip.label
                color: chip.on ? (Tokens.mono ? "#FFFFFF" : Tokens.sideAccent) : Tokens.sideText
                font.family: Theme.t.font; font.pixelSize: Theme.fs(cr.fontSize); font.weight: chip.on ? Font.DemiBold : Font.Normal
            }
            MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: cr.picked(chip.value) }
            Accessible.role: Accessible.RadioButton
            Accessible.name: chip.label
            Accessible.checked: chip.on
        }
    }
}
