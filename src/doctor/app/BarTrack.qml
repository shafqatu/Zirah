import QtQuick
import Zirah.Ui

// A bar: how much of something (0–1), in a colour, on the look's track.
// `parts` instead draws several in a row: [{ value, color, hatched }], each a
// share of the whole; hatched ones are what could go.
Rectangle {
    id: bar
    property real value: 0
    property color fill: DoctorLook.accent
    property var parts: []
    property int thickness: 8
    width: parent ? parent.width : 100
    height: thickness
    radius: DoctorLook.square ? 0 : thickness / 2
    color: DoctorLook.track
    border.width: DoctorLook.mono ? 1 : 0
    border.color: DoctorLook.ink
    clip: true
    Rectangle {
        visible: bar.parts.length === 0
        width: Math.max(0, Math.min(1, bar.value)) * bar.width
        height: bar.height
        radius: bar.radius
        color: bar.fill
    }
    Row {
        visible: bar.parts.length > 0
        height: bar.height
        Repeater {
            model: bar.parts
            delegate: Item {
                required property var modelData
                width: Math.max(0, modelData.value) * bar.width
                height: bar.height
                Rectangle { anchors.fill: parent; color: modelData.hatched ? "transparent" : modelData.color }
                // Hatching: what could go (a stripe every 6 pixels)
                Item {
                    visible: modelData.hatched === true
                    anchors.fill: parent
                    clip: true
                    Repeater {
                        model: Math.ceil((parent.width + bar.height) / 6)
                        delegate: Rectangle {
                            required property int index
                            x: index * 6; y: -2               // leaning left: from 0 to width + height covers both ends
                            width: 2; height: bar.height * 1.6
                            rotation: 45; transformOrigin: Item.TopLeft
                            color: DoctorLook.hatch
                        }
                    }
                }
            }
        }
    }
}
