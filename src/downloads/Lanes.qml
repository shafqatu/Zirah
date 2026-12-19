import QtQuick
import Ferrix.Ui

// A download's bar: the file in equal parts, each filled as far as it has
// arrived, so pieces coming in at once show side by side.
Row {
    id: lanes
    property var fractions: []
    property color fill: Theme.c.accent
    property int barHeight: 6
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property color track: mono ? c.bg : (Theme.dark ? Qt.rgba(1, 1, 1, 0.14) : (t.style === "unix" ? "#9EA3B2" : (t.style === "gray" ? "#C8C8C8" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.1))))
    spacing: 2
    height: barHeight
    Repeater {
        model: lanes.fractions.length
        delegate: Rectangle {
            required property int index
            readonly property real modelData: lanes.fractions[index] || 0
            width: (lanes.width - lanes.spacing * (lanes.fractions.length - 1)) / Math.max(1, lanes.fractions.length)
            height: lanes.barHeight
            radius: lanes.t.appRadius === 0 ? 0 : 3
            color: lanes.track
            border.width: lanes.mono ? 1 : 0
            border.color: lanes.c.text
            clip: true
            Rectangle {
                width: parent.width * Math.max(0, Math.min(1, modelData))
                height: parent.height
                radius: parent.radius
                color: lanes.fill
                Behavior on width { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.durSlow } }
            }
        }
    }
}
