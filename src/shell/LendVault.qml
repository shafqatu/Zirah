import QtQuick
import Zirah.Ui
import Zirah.Shell

// The vault door, Zirah's own (the Switching card): a steel ring with twelve
// bolts, the plate, and the wheel's three spokes with brass knobs
Item {
    id: vault
    property int size: 120
    readonly property real k: size / 240
    readonly property var p: LendLook.vault
    readonly property bool mono: LendLook.mono
    width: size; height: size

    Rectangle {
        anchors.centerIn: parent
        width: 236 * vault.k; height: width; radius: width / 2
        border.width: vault.mono ? 1.5 : 0; border.color: vault.p.line
        gradient: Gradient {
            GradientStop { position: 0; color: vault.p.r1 }
            GradientStop { position: 1; color: vault.p.r2 }
        }
    }
    Repeater {
        model: 12
        delegate: Rectangle {
            required property int index
            readonly property real a: index * Math.PI / 6
            width: 12 * vault.k; height: width; radius: width / 2
            x: vault.size / 2 + 104 * vault.k * Math.cos(a) - width / 2
            y: vault.size / 2 + 104 * vault.k * Math.sin(a) - width / 2
            color: vault.p.bolt
            border.width: vault.mono ? 1 : 0; border.color: vault.p.line
        }
    }
    Rectangle {
        anchors.centerIn: parent
        width: 188 * vault.k; height: width; radius: width / 2
        border.width: 1.5; border.color: vault.p.line
        gradient: Gradient {
            GradientStop { position: 0; color: vault.p.p1 }
            GradientStop { position: 0.55; color: vault.p.p2 }
            GradientStop { position: 1; color: vault.p.p3 }
        }
    }
    Rectangle {
        anchors.centerIn: parent
        width: 140 * vault.k; height: width; radius: width / 2
        color: "transparent"
        border.width: Math.max(1, 3 * vault.k); border.color: vault.p.ring
    }
    // The wheel: spokes down, up-left and up-right
    Repeater {
        model: [90, 210, 330]
        delegate: Item {
            required property var modelData
            x: vault.size / 2; y: vault.size / 2
            rotation: modelData
            transformOrigin: Item.TopLeft
            Rectangle {
                x: -4.5 * vault.k; y: -4.5 * vault.k
                width: 60.5 * vault.k; height: 9 * vault.k; radius: height / 2
                color: vault.p.spoke
            }
            Rectangle {
                x: 56 * vault.k - width / 2; y: -width / 2
                width: 18 * vault.k; height: width; radius: width / 2
                color: vault.p.knob
                border.width: Math.max(1, 1.5 * vault.k); border.color: vault.p.line
            }
        }
    }
    Rectangle {
        anchors.centerIn: parent
        width: 36 * vault.k; height: width; radius: width / 2
        color: vault.p.hub
        border.width: Math.max(1, 2 * vault.k); border.color: vault.p.line
    }
}
