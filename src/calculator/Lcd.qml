import QtQuick
import Zirah.Calculator
import "Look.js" as Look

// An LCD: a recessed window of green glass in a dark bezel, with a soft
// sheen across it. Dark ink; unlit segments and dots show faintly. Backlit
// (brighter, yellow-green) in the dark looks; grey in Mono. What it shows
// goes in as children, on the glass.
Item {
    id: lcd
    property string kind: "green"
    property real radius: 8
    property real bezel: 7
    property bool square: false
    property bool grain: false          // the fine dot pattern of a big screen
    default property alias content: glass.data
    readonly property var cols: Look.lcd(kind)
    readonly property color ink: cols[2]
    readonly property color glassColor: cols[0]
    readonly property bool lit: kind === "lit"
    readonly property bool mono: kind === "mono"

    // the bezel: dark, with a light lower lip like moulded plastic
    Rectangle {
        anchors.fill: parent
        radius: lcd.square ? 0 : lcd.radius + 3
        gradient: Gradient {
            GradientStop { position: 0; color: lcd.mono ? "#000000" : "#1F2328" }
            GradientStop { position: 1; color: lcd.mono ? "#000000" : "#3A4047" }
        }
    }
    Rectangle {
        visible: !lcd.mono
        anchors.fill: parent; anchors.margins: 1
        radius: lcd.square ? 0 : lcd.radius + 2
        color: "transparent"
        border.width: 1; border.color: Qt.rgba(1, 1, 1, 0.10)
    }
    // the glass
    Rectangle {
        id: glass
        anchors.fill: parent; anchors.margins: lcd.bezel
        radius: lcd.square ? 0 : lcd.radius
        clip: true
        gradient: Gradient {
            GradientStop { position: 0; color: lcd.cols[0] }
            GradientStop { position: 1; color: lcd.cols[1] }
        }
        // a backlight's glow from the middle (fainter on a big screen)
        Rectangle {
            visible: lcd.lit
            opacity: lcd.grain ? 0.55 : 1
            anchors.centerIn: parent
            width: parent.width * 0.9; height: parent.height * 0.7
            radius: height / 2
            color: Qt.rgba(1, 1, 0.75, 0.12)
        }
        LcdGrain { visible: lcd.grain; anchors.fill: parent; z: 9 }
        // inner shadow along the top and left: the glass sits below the bezel
        Rectangle {
            width: parent.width; height: 5; z: 10
            gradient: Gradient { GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0.22) } GradientStop { position: 1; color: "transparent" } }
        }
        Rectangle {
            width: 4; height: parent.height; z: 10
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0.14) } GradientStop { position: 1; color: "transparent" }
            }
        }
        // the sheen
        Rectangle {
            z: 11
            visible: !lcd.mono
            width: parent.width * 0.55; height: parent.height * 3
            x: parent.width * 0.52; y: -parent.height
            rotation: 24
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "transparent" }
                GradientStop { position: 0.5; color: Qt.rgba(1, 1, 1, lcd.lit ? 0.10 : 0.16) }
                GradientStop { position: 1; color: "transparent" }
            }
        }
    }
}
