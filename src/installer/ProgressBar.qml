import QtQuick
import Ferrix.Ui

// Progress: filled to `value` (0-1), or a sliding band while it isn't known (value < 0).
Item {
    id: bar
    property real value: -1
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color ink: c.mono ? Look.ink : c.accent
    implicitHeight: 8
    Accessible.role: Accessible.ProgressBar

    Rectangle {
        id: track
        anchors.fill: parent
        radius: bar.c.square ? 0 : height / 2
        color: bar.c.mono ? Look.paper : bar.c.tOff
        border.width: bar.c.mono || bar.t.bevel ? 1 : 0
        border.color: bar.c.mono ? Look.ink : bar.t.bevelDark
        clip: true
        Rectangle {
            visible: bar.value >= 0
            width: Math.max(height, track.width * Math.min(1, bar.value)); height: parent.height
            radius: track.radius
            color: bar.ink
        }
        Rectangle {
            id: band
            visible: bar.value < 0
            width: track.width * 0.3; height: parent.height
            radius: track.radius
            color: bar.ink
            x: Theme.reduceMotion ? (track.width - width) / 2 : 0
            SequentialAnimation on x {
                running: band.visible && !Theme.reduceMotion
                loops: Animation.Infinite
                NumberAnimation { from: -band.width; to: track.width; duration: Theme.durRun; easing.type: Easing.InOutQuad }
            }
        }
    }
}
