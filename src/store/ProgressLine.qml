import QtQuick
import Ferrix.Ui
import Ferrix.Store

// A thin progress bar in the accent (0–100).
Rectangle {
    id: bar
    property real value: 0
    property color fill: Look.accentFill
    height: 6
    radius: Look.square ? 0 : 3
    color: Look.track
    border.width: Look.mono ? 1 : 0
    border.color: Look.ink
    Rectangle {
        width: Math.max(height, parent.width * Math.min(100, Math.max(0, bar.value)) / 100)
        height: parent.height
        radius: parent.radius
        color: bar.fill
        Behavior on width { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.durSlow } }
    }
}
