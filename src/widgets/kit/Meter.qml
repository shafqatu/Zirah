import QtQuick

// A bar: value 0–1 of it in color, the rest the look's track. From the
// left, or from the right in right-to-left languages.
Item {
    id: meter
    property real value: 0
    property color color: Look.accent
    implicitWidth: 168
    implicitHeight: 6
    readonly property real part: Math.max(0, Math.min(1, isNaN(value) ? 0 : value))

    Rectangle {
        anchors.fill: parent
        radius: Look.square ? 0 : height / 2
        color: Look.track
        border.width: Look.mono ? 1 : 0
        border.color: Look.ink
    }
    Rectangle {
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: Math.round(parent.width * meter.part)
        visible: width > 0
        radius: Look.square ? 0 : height / 2
        color: meter.color
    }
}
