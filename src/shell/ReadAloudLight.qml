import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Shell

// The violet "Reading aloud" capsule in the top bar while read aloud reads
// (canvas "Voice typing & read aloud", board "Read aloud"; readaloud.h):
// light violet with deep violet words, as drawn ("Reading paused" while it
// waits). A click pauses it or goes on, like the card's middle button.
// Drawn like ReaderLight.qml's capsule.
Item {
    id: light
    property var sz: ({ cap: 26, font: 13 })
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray"
    readonly property bool night: t.night === true
    readonly property bool dark: t.dark === true
    readonly property string state: ReadAloud.state
    readonly property string text: state === "reading" || state === "starting" || state === "taking" ? qsTr("Reading aloud")
                                  : state === "paused" ? qsTr("Reading paused") : ""
    readonly property color fill: mono ? (night ? "#FFFFFF" : "#000000") : dark ? "#7C3AED" : "#EDE9FE"
    readonly property color ink: mono ? (night ? "#000000" : "#FFFFFF") : dark ? "#FFFFFF" : "#5B21B6"
    readonly property color mark: mono ? ink : dark ? "#FFFFFF" : "#7C3AED"

    visible: text !== ""
    width: visible ? inner.implicitWidth + 16 : 0
    height: sz.cap
    Accessible.role: Accessible.Button
    Accessible.name: state === "paused" ? qsTr("Reading paused. Go on reading") : qsTr("Reading aloud. Pause")

    Rectangle {
        anchors.fill: parent
        radius: light.square ? 0 : light.mono ? 3 : height / 2
        color: light.fill
        border.width: light.mono || light.square ? 1 : 0
        border.color: light.mono ? (light.night ? "#FFFFFF" : "#000000") : "#5E6373"
        Rectangle { visible: area.containsMouse; anchors.fill: parent; radius: parent.radius; color: Qt.alpha(light.ink, 0.12) }
    }
    Row {
        id: inner
        anchors.centerIn: parent
        spacing: 5
        // A speaker; its wave moves while it talks
        Shape {
            width: 13; height: 13
            anchors.verticalCenter: parent.verticalCenter
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: light.mark; strokeWidth: 1.6; fillColor: light.mark
                joinStyle: ShapePath.RoundJoin
                scale: Qt.size(13 / 14, 13 / 14)
                PathSvg { path: "M2 5h2.5L8 2v10L4.5 9H2z" }
            }
            ShapePath {
                strokeColor: light.mark; strokeWidth: 1.6; fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                scale: Qt.size(13 / 14, 13 / 14)
                PathSvg { path: ReadAloud.talking ? "M10 4.5a3.5 3.5 0 0 1 0 5" : "M10 6a1.6 1.6 0 0 1 0 2" }
            }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: light.text
            color: light.ink
            font.family: light.t.font; font.pixelSize: light.sz.font - 1; font.weight: Font.DemiBold
        }
    }
    MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: ReadAloud.togglePause() }
    HoverTip { target: area; hovered: area.containsMouse; text: light.Accessible.name }
}
