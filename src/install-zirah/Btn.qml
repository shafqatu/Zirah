import QtQuick
import Zirah.Ui

// A button at the foot of a step, as the board draws them: the theme's
// primary (Gel's glossy pill, Unix Classic's bevel, Gray Classic's and
// Mono's ringed default button), secondary, or the red one for erasing.
Item {
    id: b
    property string text: ""
    property string kind: "secondary"          // primary | secondary | danger
    property bool enabled: true
    property int pad: kind === "secondary" ? 16 : 22
    signal clicked()
    readonly property var t: Theme.t
    readonly property bool primary: kind === "primary"
    readonly property bool danger: kind === "danger"
    // The default button's ring (Gray Classic, Mono) sits outside
    readonly property bool ringed: (primary || danger) && (Look.gray || Look.mono)
    implicitWidth: label.implicitWidth + 2 * pad
    implicitHeight: 32
    opacity: enabled ? 1 : 0.45
    activeFocusOnTab: enabled
    Accessible.role: Accessible.Button
    Accessible.name: text
    Keys.onSpacePressed: if (enabled) clicked()
    Keys.onReturnPressed: if (enabled) clicked()

    Rectangle {
        visible: b.ringed
        anchors.fill: parent; anchors.margins: -3
        radius: face.radius + 3
        color: "transparent"
        border.width: 1; border.color: Look.ink
    }
    Rectangle {
        id: face
        anchors.fill: parent
        radius: b.t.pRadius
        border.width: b.danger ? (Qt.color(Look.btn.dBorder).a > 0 ? (Look.unix || Look.mono ? 2 : 1) : 0)
                    : b.primary ? (b.t.pBorder === "transparent" ? 0 : (Look.unix || Look.mono ? 2 : 1)) : 1
        border.color: b.danger ? Look.btn.dBorder : b.primary ? b.t.pBorder : b.t.sBorder
        gradient: Gradient {
            GradientStop { position: 0; color: b.danger ? Look.btn.dA : b.primary ? b.t.pBg : b.t.sBg }
            GradientStop { position: 1; color: b.danger ? Look.btn.dB : b.primary ? b.t.pBg2 : b.t.sBg2 }
        }
        // Gel and Glass: the glossy top half
        Rectangle {
            visible: (Look.gel || b.t.style === "glass") && b.kind !== "secondary"
            x: 1; y: 1; width: parent.width - 2; height: parent.height / 2 - 1
            radius: Math.max(0, parent.radius - 1)
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.rgba(1, 1, 1, Look.gel ? 0.45 : 0.25) }
                GradientStop { position: 1; color: Qt.rgba(1, 1, 1, 0.08) }
            }
        }
        // Unix Classic: the bevel, light above and dark below
        Item {
            visible: Look.unix
            anchors.fill: parent; anchors.margins: face.border.width
            Rectangle { width: parent.width; height: 2; color: b.danger ? Qt.rgba(1, 1, 1, 0.35) : b.t.bevelLight }
            Rectangle { width: 2; height: parent.height; color: b.danger ? Qt.rgba(1, 1, 1, 0.35) : b.t.bevelLight }
            Rectangle { y: parent.height - 2; width: parent.width; height: 2; color: b.danger ? Qt.rgba(0, 0, 0, 0.35) : b.t.bevelDark }
            Rectangle { x: parent.width - 2; width: 2; height: parent.height; color: b.danger ? Qt.rgba(0, 0, 0, 0.35) : b.t.bevelDark }
        }
        Rectangle {
            anchors.fill: parent; radius: parent.radius
            color: mouse.pressed ? Qt.rgba(0, 0, 0, 0.12) : mouse.containsMouse ? (b.kind === "secondary" ? Theme.c.hover : Qt.rgba(1, 1, 1, 0.12)) : "transparent"
        }
        Rectangle {   // keyboard focus
            visible: b.activeFocus
            anchors.fill: parent; anchors.margins: b.ringed ? -6 : -3
            radius: parent.radius + 3
            color: "transparent"; border.width: 2; border.color: Look.k.acc
        }
    }
    Text {
        id: label
        anchors.centerIn: parent
        text: b.text
        color: b.danger ? Look.btn.dText : b.primary ? b.t.pText : b.t.sText
        font.family: b.t.font; font.pixelSize: Theme.fs(13)
        font.weight: b.kind === "secondary" ? Font.Normal : Font.DemiBold
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; enabled: b.enabled; cursorShape: Qt.PointingHandCursor; onClicked: b.clicked() }
}
