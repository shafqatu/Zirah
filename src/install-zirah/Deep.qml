import QtQuick
import Zirah.Ui

// A deep card in a colour, with white writing (Installing, the one-time
// code, Done): a gradient, faint rings for decoration, the classic bevels
Item {
    id: deep
    property color hue: Look.installHue
    // Decoration: [{ right, top, size, width }] measured from the top right
    property var rings: []
    default property alias content: inner.data
    readonly property var d: Look.deep(hue)
    readonly property real radius: Look.k.heroR

    Rectangle {   // Mono's hard shadow
        visible: Look.mono
        x: 2; y: 2; width: parent.width; height: parent.height
        color: Look.ink
    }
    Rectangle {
        id: face
        anchors.fill: parent
        radius: deep.radius
        clip: true
        border.width: Qt.color(deep.d.border).a > 0 ? 1 : 0
        border.color: deep.d.border
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: deep.d.a }
            GradientStop { position: 1; color: deep.d.b }
        }
        Repeater {
            model: deep.rings
            delegate: Rectangle {
                required property var modelData
                x: face.width - modelData.right - modelData.size
                y: modelData.top
                width: modelData.size; height: modelData.size
                radius: modelData.size / 2
                color: "transparent"
                border.width: modelData.width
                border.color: deep.d.soft
            }
        }
    }
    // Light and dark inner edges: Unix Classic's bevel, Gray Classic's highlight, the glassy top line
    Rectangle { visible: !Look.mono; x: deep.radius; y: 1; width: parent.width - 2 * deep.radius; height: Look.unix ? 2 : 1
                color: Look.unix ? Qt.rgba(1, 1, 1, 0.3) : Look.gray ? Qt.rgba(1, 1, 1, 0.4) : Qt.rgba(1, 1, 1, Look.dk ? 0.12 : (Look.gel ? 0.45 : 0)) }
    Rectangle { visible: Look.unix || Look.gray; x: 1; y: 1; width: Look.unix ? 2 : 1; height: parent.height - 2
                color: Look.unix ? Qt.rgba(1, 1, 1, 0.3) : Qt.rgba(1, 1, 1, 0.4) }
    Rectangle { visible: Look.unix; x: 1; y: parent.height - 3; width: parent.width - 2; height: 2; color: Qt.rgba(0, 0, 0, 0.35) }
    Rectangle { visible: Look.unix; x: parent.width - 3; y: 1; width: 2; height: parent.height - 2; color: Qt.rgba(0, 0, 0, 0.35) }
    Item {
        id: inner
        anchors.fill: parent
    }
}
