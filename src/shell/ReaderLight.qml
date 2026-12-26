import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Shell

// The violet "Screen reader" capsule in the top bar while the screen reader
// runs (canvas board AccessibilityMore, step "Screen reader"; reader.h), and
// "Getting the screen reader…" while its add-on comes. A click opens Control
// Panel › Accessibility › Screen reader. Drawn like CastLight.qml's capsule.
Item {
    id: light
    property var sz: ({ cap: 26, font: 13 })
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray"
    readonly property bool night: t.night === true
    readonly property string text: Reader.state === "on" ? qsTr("Screen reader")
                                  : Reader.state === "starting" ? qsTr("Screen reader…")
                                  : Reader.state === "getting" ? (Reader.progress > 0 ? qsTr("Getting the screen reader… %1%").arg(Reader.progress)
                                                                                      : qsTr("Getting the screen reader…")) : ""
    readonly property color fill: mono ? (night ? "#FFFFFF" : "#000000") : t.style === "unix" ? Qt.darker("#7C3AED", 1.25) : "#7C3AED"
    readonly property color ink: mono ? (night ? "#000000" : "#FFFFFF") : "#FFFFFF"

    visible: text !== ""
    width: visible ? inner.implicitWidth + 16 : 0
    height: sz.cap
    Accessible.role: Accessible.Button
    Accessible.name: Reader.talking ? qsTr("Screen reader, talking. Open its settings") : qsTr("Screen reader. Open its settings")

    Rectangle {
        anchors.fill: parent
        radius: light.square ? 0 : light.mono ? 3 : height / 2
        color: light.fill
        border.width: light.mono || light.square ? 1 : 0
        border.color: light.mono ? (light.night ? "#FFFFFF" : "#000000") : "#5E6373"
        Rectangle {
            visible: light.t.style === "gel"
            anchors.fill: parent; anchors.margins: 1
            radius: Math.max(0, parent.radius - 1)
            gradient: Gradient {
                GradientStop { position: 0; color: Qt.rgba(1, 1, 1, 0.45) }
                GradientStop { position: 0.55; color: Qt.rgba(1, 1, 1, 0) }
            }
        }
        Rectangle { visible: open.containsMouse; anchors.fill: parent; radius: parent.radius; color: Qt.alpha(light.ink, 0.14) }
    }
    Row {
        id: inner
        anchors.centerIn: parent
        spacing: 5
        // A speaker; its waves move while it talks
        Shape {
            width: 13; height: 13
            anchors.verticalCenter: parent.verticalCenter
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: light.ink; strokeWidth: 2; fillColor: "transparent"
                capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                scale: Qt.size(13 / 24, 13 / 24)
                PathSvg { path: "M4 10v4h4l5 4V6L8 10z" }
            }
            ShapePath {
                strokeColor: light.ink; strokeWidth: 2; fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                scale: Qt.size(13 / 24, 13 / 24)
                PathSvg { path: Reader.talking ? "M16 9a4 4 0 0 1 0 6 M19 6a8 8 0 0 1 0 12" : "M16 9a4 4 0 0 1 0 6" }
            }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: light.text
            color: light.ink
            font.family: light.t.font; font.pixelSize: light.sz.font - 1; font.weight: Font.DemiBold
        }
    }
    MouseArea { id: open; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Reader.openSettings() }
    HoverTip { target: open; hovered: open.containsMouse; text: light.Accessible.name }
}
