import QtQuick
import Zirah.Ui
import Zirah.Clocks

// The week's seven days as small round letters, Monday first; the alarm's
// days filled in the accent. Clickable in the alarm sheet.
Row {
    id: dots
    property var days: []           // 1 Monday … 7 Sunday
    property bool editable: false
    property real size: 18
    property bool dim: false
    signal toggled(int day)
    spacing: size > 24 ? 8 : 4
    Repeater {
        model: 7
        delegate: Rectangle {
            id: dot
            required property int index
            readonly property bool on: dots.days.indexOf(index + 1) >= 0
            // a pill when the day's short name is a whole word (Urdu, Pashto)
            width: Math.max(dots.size, letter.implicitWidth + 8); height: dots.size
            radius: Look.square ? (Look.mono ? 0 : 2) : height / 2
            color: on ? (dots.dim ? Look.rgba(Look.accentFill, 0.55) : Look.accentFill) : (Look.mono ? Look.paper : Look.track)
            border.width: Look.mono ? (on ? 2 : 1) : 0
            border.color: Look.ink
            Text {
                id: letter
                anchors.centerIn: parent
                text: Look.dayLetters[dot.index]
                color: dot.on ? (Look.mono ? Look.paper : "#FFFFFF") : Theme.c.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(dots.size > 24 ? 13 : 9.5); font.weight: Font.Bold
            }
            MouseArea {
                id: dotMouse
                anchors.fill: parent
                enabled: dots.editable
                hoverEnabled: true
                cursorShape: dots.editable ? Qt.PointingHandCursor : Qt.ArrowCursor
                onClicked: dots.toggled(dot.index + 1)
            }
            Accessible.role: dots.editable ? Accessible.CheckBox : Accessible.StaticText
            Accessible.name: Look.dayNames[(dot.index + 1) % 7]
            Accessible.checked: dot.on
            // The day's whole name (the dot shows its first letter)
            HoverTip { target: dot; hovered: dotMouse.containsMouse; text: dot.Accessible.name }
        }
    }
}
