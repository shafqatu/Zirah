import QtQuick
import QtQuick.Window
import QtQuick.Shapes
import Zirah.Ui

// The dashed red frame around a recorded area and the chip under it
// ("Recording this area · 2000 × 1200 · 60 fps"). Drawn just outside the
// area on a zirah-capture-hidden surface, so it is never in the recording;
// it takes no clicks (one pixel at its outer corner, as layer surfaces need
// some input region).
Window {
    id: win
    required property RecordingState ui
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus
    transientParent: null
    visible: false
    title: "Recording frame"     // for tests; Wayfire knows layer surfaces by their namespace

    readonly property var t: Theme.t
    readonly property bool square: t.winRadius === 0
    readonly property bool mono: t.style === "mono"
    readonly property color ink: t.danger
    readonly property int margin: 4
    readonly property int chipRoom: 30
    // The area in this surface's coordinates
    property real ax: 0
    property real ay: 0
    property bool chipBelow: true

    Component.onCompleted: {
        const a = ui.local, s = ui.screen
        chipBelow = a.y + a.height + margin + chipRoom <= s.height
        const x0 = Math.max(0, a.x - margin), y0 = Math.max(0, a.y - margin)
        const x1 = Math.min(s.width, a.x + a.width + margin)
        const y1 = Math.min(s.height, a.y + a.height + margin + (chipBelow ? chipRoom : 0))
        width = Math.max(1, x1 - x0); height = Math.max(1, y1 - y0)
        ax = a.x - x0; ay = a.y - y0
        RecorderLayer.setup(win, "zirah-capture-hidden-recframe", ui.screenName, x0, y0, RecorderLayer.Overlay)
        RecorderLayer.setInputRect(win, 0, 0, 1, 1)
        visible = true
    }

    Shape {
        anchors.fill: parent
        ShapePath {
            strokeColor: win.ink
            strokeWidth: 2
            strokeStyle: ShapePath.DashLine
            dashPattern: [3, 2]
            fillColor: "transparent"
            // Centred 2 px outside the edge: the stroke stays off the area
            startX: win.ax - 2; startY: win.ay - 2
            PathLine { x: win.ax + win.ui.local.width + 2; y: win.ay - 2 }
            PathLine { x: win.ax + win.ui.local.width + 2; y: win.ay + win.ui.local.height + 2 }
            PathLine { x: win.ax - 2; y: win.ay + win.ui.local.height + 2 }
            PathLine { x: win.ax - 2; y: win.ay - 2 }
        }
    }

    Rectangle {
        x: win.chipBelow ? win.ax : win.ax + 8
        y: win.chipBelow ? win.ay + win.ui.local.height + 8 : win.ay + win.ui.local.height - height - 8
        width: chip.implicitWidth + 16
        height: 22
        radius: win.square ? 0 : 5
        color: win.mono ? (Theme.dark ? "#FFFFFF" : "#000000") : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.86)
        Text {
            id: chip
            anchors.centerIn: parent
            text: qsTr("Recording this area · %1 × %2 · %3 fps").arg(Recorder.frameSize.width).arg(Recorder.frameSize.height).arg(Recorder.fps)
            color: win.mono && Theme.dark ? "#000000" : "#FFFFFF"
            font.family: win.t.font; font.pixelSize: Theme.fs(11.5)
            font.features: { "tnum": 1 }
        }
    }

    Repainter {}
}
