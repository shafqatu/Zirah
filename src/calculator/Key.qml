import QtQuick
import Ferrix.Ui

// One key of the simple keypad, painted the theme's way: digits like the
// theme's buttons, operators and functions on the segment colour, = as the
// main action. Lights up briefly when typed on the keyboard too.
Item {
    id: key
    property string label: ""
    property string name: label
    property string kind: "digit"           // digit, op, fn, eq
    property bool lit: false
    signal clicked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool eq: kind === "eq"
    readonly property bool shaded: kind === "op" || kind === "fn"
    readonly property real radius: c.square ? 0 : (t.style === "gel" ? 14 : 10)
    readonly property bool down: mouse.pressed || lit

    Accessible.role: Accessible.Button
    Accessible.name: name
    Accessible.onPressAction: key.clicked()

    // Gray Classic and Mono ring their default button
    Rectangle {
        visible: key.eq && (key.t.style === "gray" || key.t.style === "mono")
        anchors.fill: parent; anchors.margins: -3
        radius: key.radius > 0 ? key.radius + 3 : 0
        color: "transparent"
        border.width: 1; border.color: key.c.text
    }
    Rectangle {
        id: face
        anchors.fill: parent
        radius: key.radius
        border.width: key.eq ? (key.t.pBorder === "transparent" ? 0 : (key.t.style === "unix" || key.t.style === "mono" ? 2 : 1)) : 1
        border.color: key.eq ? key.t.pBorder : key.c.sBorder
        gradient: Gradient {
            GradientStop { position: 0; color: key.eq ? key.t.pBg : (key.shaded ? key.c.segBg : key.c.sBg) }
            GradientStop { position: 1; color: key.eq ? key.t.pBg2 : (key.shaded ? key.c.segBg : key.c.sBg2) }
        }
        // Glossy top half in Gel (and on Glass's blue key)
        Rectangle {
            visible: key.t.gloss && (key.eq || key.t.style === "gel")
            x: 1; y: 1; width: parent.width - 2; height: parent.height / 2 - 1
            radius: Math.max(0, key.radius - 1)
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.rgba(1, 1, 1, key.eq ? 0.45 : 0.6) }
                GradientStop { position: 1; color: Qt.rgba(1, 1, 1, 0.08) }
            }
        }
        // Bevel in the classic themes: light top left, dark bottom right (sunken while pressed)
        Item {
            visible: key.t.bevel
            anchors.fill: parent; anchors.margins: 1
            readonly property int w: key.t.style === "unix" ? 2 : 1
            readonly property color hi: key.down ? key.t.bevelDark : key.t.bevelLight
            readonly property color lo: key.down ? key.t.bevelLight : key.t.bevelDark
            Rectangle { width: parent.width; height: parent.w; color: parent.hi }
            Rectangle { width: parent.w; height: parent.height; color: parent.hi }
            Rectangle { y: parent.height - parent.w; width: parent.width; height: parent.w; color: parent.lo }
            Rectangle { x: parent.width - parent.w; width: parent.w; height: parent.height; color: parent.lo }
        }
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: key.down ? (key.c.mono ? Theme.t.cText : Qt.rgba(0, 0, 0, 0.12))
                            : (mouse.containsMouse ? (key.eq ? Qt.rgba(1, 1, 1, 0.14) : key.c.hover) : "transparent")
        }
    }
    Text {
        anchors.centerIn: parent
        anchors.verticalCenterOffset: key.down && key.t.bevel ? 1 : 0
        text: key.label
        color: key.c.mono && key.down ? Theme.t.cBg
             : key.eq ? key.t.pText
             // (Unix Classic's slate accent is too faint on its grey keys)
             : (key.kind === "op" && key.t.style !== "unix" ? key.t.accentInk : key.c.sText)
        font.family: key.t.font
        font.pixelSize: Theme.fs(19)
        font.weight: Font.Medium
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: key.clicked() }
}
