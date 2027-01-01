import QtQuick
import QtQuick.Shapes
import Zirah.Ui

// Close, minimize and maximize, drawn like the window frames in each theme
// (the same look src/decoration paints for other apps' windows).
//
// Resting the pointer on maximize for 0.45 s opens the desktop's Arrange card
// under it; a right click on it or a 0.5 s press opens it at once, and a click
// still maximizes (the board SnapLayoutsA). Tab reaches the buttons; Space and
// Enter press them, ↓ on maximize opens the card.
Row {
    id: buttons
    property bool active: true
    property bool maximized: false
    // The Arrange card may open (TitleBar: not with the window's menu open)
    property bool arrange: true
    signal closeClicked()
    signal minimizeClicked()
    signal maximizeClicked()
    // The card under the maximize button, asked of the desktop (WindowArrange: it
    // opens only for this window, with the pointer on the button or just after a key)
    function askArrange(always) { return (always === true || buttons.arrange) && WindowArrange.ask(maxButton.hitArea) }
    readonly property var t: Theme.t
    // Close at the outer end (on the right in an English app on an Urdu desktop: TitleBar.qml)
    property bool reversed: false
    layoutDirection: reversed ? Qt.RightToLeft : Qt.LeftToRight
    spacing: t.wbGap

    component WinButton: Item {
        id: b
        property string kind: "close"
        property string label: ""
        property bool arranges: false           // maximize: the Arrange card too
        readonly property Item hitArea: mouse
        signal clicked()
        readonly property var t: Theme.t
        readonly property int s: t.wbSize
        readonly property var fill: buttons.active ? t.wbFill : t.wbFillOff
        readonly property color border: buttons.active ? (t.wbBorder || "transparent") : (t.wbBorderOff || t.wbBorder || "transparent")
        width: s; height: s
        Accessible.role: Accessible.Button
        Accessible.name: label
        Accessible.onPressAction: b.clicked()
        activeFocusOnTab: true
        Keys.onSpacePressed: b.clicked()
        Keys.onReturnPressed: b.clicked()
        Keys.onEnterPressed: b.clicked()
        Keys.onDownPressed: (e) => { e.accepted = b.arranges && buttons.askArrange() }

        // Where the keyboard is: a ring around it
        Rectangle {
            visible: b.activeFocus
            anchors.fill: parent; anchors.margins: -4
            radius: face.radius > 0 ? face.radius + 4 : 0
            color: "transparent"
            border.width: 2
            border.color: b.t.style === "mono" ? "transparent" : Qt.rgba(Qt.color(b.t.accent).r, Qt.color(b.t.accent).g, Qt.color(b.t.accent).b, 0.3)
        }
        Rectangle {
            visible: b.activeFocus
            anchors.fill: parent; anchors.margins: -2
            radius: face.radius > 0 ? face.radius + 2 : 0
            color: "transparent"
            border.width: 2
            border.color: b.t.style === "mono" ? b.t.text : b.t.accent
        }

        // Face
        Rectangle {
            id: face
            anchors.fill: parent
            radius: b.t.wbShape === "circle" ? width / 2 : (b.t.wbShape === "rounded" ? b.t.wbRadius : 0)
            border.width: b.border === Qt.color("transparent") ? 0 : 1
            border.color: b.border
            readonly property bool vertical: b.fill.length > 1 && b.t.wbKind === "vertical"
            readonly property color flat: b.fill.length === 1 ? b.fill[0] : "transparent"
            gradient: Gradient {
                GradientStop { position: 0; color: face.vertical ? b.fill[0] : face.flat }
                GradientStop { position: 1; color: face.vertical ? b.fill[b.fill.length - 1] : face.flat }
            }
            clip: true
            // Diagonal and radial fills (Gray Classic boxes, Gel gumdrops, Glass's
            // beads). A round button's fill is a circle of its own: clip cuts
            // only to the square around the face, not to its radius
            Shape {
                anchors.fill: parent
                visible: b.fill.length > 1 && (b.t.wbKind === "diagonal" || b.t.wbKind === "radial") && b.t.wbShape === "circle"
                antialiasing: true
                ShapePath {
                    strokeColor: "transparent"
                    fillGradient: b.t.wbKind === "radial" ? radial : linear
                    PathAngleArc { centerX: b.s / 2; centerY: b.s / 2; radiusX: b.s / 2; radiusY: b.s / 2; startAngle: 0; sweepAngle: 360 }
                }
            }
            Shape {
                anchors.fill: parent
                visible: b.fill.length > 1 && (b.t.wbKind === "diagonal" || b.t.wbKind === "radial") && b.t.wbShape !== "circle"
                ShapePath {
                    strokeColor: "transparent"
                    fillGradient: b.t.wbKind === "radial" ? radial : linear
                    startX: 0; startY: 0
                    PathLine { x: b.s; y: 0 } PathLine { x: b.s; y: b.s } PathLine { x: 0; y: b.s } PathLine { x: 0; y: 0 }
                }
                RadialGradient {
                    id: radial
                    centerX: b.s / 2; centerY: b.s * 0.3; focalX: centerX; focalY: centerY
                    centerRadius: b.s * 0.72
                    GradientStop { position: 0; color: b.fill[0] }
                    GradientStop { position: 0.45; color: b.fill[1] || b.fill[0] }
                    GradientStop { position: 1; color: b.fill[b.fill.length - 1] }
                }
                LinearGradient {
                    id: linear
                    x1: 0; y1: 0; x2: b.s; y2: b.s
                    GradientStop { position: 0; color: b.fill[0] }
                    GradientStop { position: 1; color: b.fill[b.fill.length - 1] }
                }
            }
            // Gloss cap (Gel, Glass; dim on Glass at night, so the light signs read)
            Rectangle {
                visible: b.t.wbGloss && buttons.active
                x: b.s * 0.18; y: b.s * 0.1; width: b.s * 0.64; height: b.s * 0.4; radius: height / 2
                color: Qt.rgba(1, 1, 1, b.t.wbGlossAlpha ?? 0.65)
            }
            // Bevel (Unix Classic): raised, sunken while pressed
            Item {
                visible: b.t.wbBevel
                anchors.fill: parent; anchors.margins: 1
                readonly property color tl: mouse.pressed ? "#5E6373" : "#E6E8EE"
                readonly property color br: mouse.pressed ? "#E6E8EE" : "#5E6373"
                Rectangle { width: parent.width; height: 1; color: parent.tl }
                Rectangle { width: 1; height: parent.height; color: parent.tl }
                Rectangle { y: parent.height - 1; width: parent.width; height: 1; color: parent.br }
                Rectangle { x: parent.width - 1; width: 1; height: parent.height; color: parent.br }
            }
            Rectangle {   // hover and press shade
                anchors.fill: parent; radius: parent.radius
                color: mouse.pressed ? Qt.rgba(0, 0, 0, 0.22) : (mouse.containsMouse ? Qt.rgba(0, 0, 0, 0.10) : "transparent")
            }
        }

        // Glyph: the design's 24-unit paths
        PathIcon {
            anchors.centerIn: parent
            size: Math.round(b.s * 0.62)
            lineWidth: 3.5
            color: buttons.active ? b.t.wbGlyph : b.t.wbGlyphOff
            path: b.kind === "close" ? "M6 6L18 18 M18 6L6 18"
                : (b.kind === "minimize" ? "M5 12h14" : "M9 4H4v5 M15 4h5v5 M15 20h5v-5 M9 20H4v-5")
        }
        // A click counts in the space around it too: half of what's between two
        // buttons, and most of the bar's height (easier with a touchpad)
        MouseArea {
            id: mouse
            anchors.fill: parent
            anchors.leftMargin: -buttons.spacing / 2; anchors.rightMargin: anchors.leftMargin
            anchors.topMargin: -7; anchors.bottomMargin: -7
            hoverEnabled: true
            acceptedButtons: b.arranges && buttons.arrange ? Qt.LeftButton | Qt.RightButton : Qt.LeftButton
            // The card was asked for while the pointer is here: no tip over it, and
            // a long press's release doesn't maximize
            property bool asked: false
            property bool held: false
            onContainsMouseChanged: {
                if (containsMouse && b.arranges && !pressed) rest.restart()
                else rest.stop()
                if (!containsMouse && !pressed) asked = false
            }
            onPressed: (e) => {
                rest.stop()
                held = false
                if (e.button === Qt.RightButton) asked = buttons.askArrange()
                else if (b.arranges) hold.restart()
            }
            onReleased: hold.stop()
            onCanceled: { hold.stop(); held = false }
            onClicked: (e) => {
                if (e.button !== Qt.LeftButton) return
                if (held) { held = false; return }
                b.clicked()
            }
            // Resting on it (passing over doesn't), and a long press
            Timer { id: rest; interval: 450; onTriggered: if (mouse.containsMouse && !mouse.pressed) mouse.asked = buttons.askArrange() }
            Timer { id: hold; interval: 500; onTriggered: if (mouse.pressed && mouse.containsMouse) { mouse.held = buttons.askArrange(); mouse.asked = mouse.held } }
        }
        HoverTip { target: mouse; hovered: mouse.containsMouse && !mouse.asked; text: b.label }
    }

    WinButton { kind: "close"; label: qsTr("Close"); onClicked: buttons.closeClicked() }
    WinButton { kind: "minimize"; label: qsTr("Minimize"); onClicked: buttons.minimizeClicked() }
    WinButton { id: maxButton; kind: "maximize"; arranges: true; label: buttons.maximized ? qsTr("Restore") : qsTr("Maximize"); onClicked: buttons.maximizeClicked() }
}
