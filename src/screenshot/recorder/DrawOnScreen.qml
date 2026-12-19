import QtQuick
import QtQuick.Window
import QtQuick.Shapes
import Ferrix.Ui

// Drawing on the screen while recording: a surface over the recorded area
// (namespace ferrix-draw-on-screen, so the recording includes it), on the
// Top layer: above the windows, below the recording bar and the camera
// bubble. While drawing is on it takes the pointer over the whole area (and
// the keyboard on demand, for Esc); while off, clicks go through to the apps.
// Each stroke fades 3 seconds after it is drawn (board: "Fades after 3 s").
Window {
    id: win
    required property RecordingState ui
    color: "transparent"
    flags: Qt.FramelessWindowHint
    transientParent: null
    visible: false
    title: "Drawing"     // for tests; Wayfire knows layer surfaces by their namespace

    readonly property bool drawing: ui.drawing
    readonly property int penWidth: 4
    property var live: []          // the stroke being drawn: points
    property int nextId: 0

    Component.onCompleted: {
        const a = ui.local
        width = a.width; height = a.height
        RecorderLayer.setup(win, "ferrix-draw-on-screen", ui.screenName, a.x, a.y, RecorderLayer.Top)
        updateInput()
        visible = true
    }
    onDrawingChanged: { updateInput(); if (!drawing) live = [] }
    function updateInput() {
        if (drawing) RecorderLayer.setInputRect(win, 0, 0, width, height)
        else RecorderLayer.setInputRect(win, 0, 0, 1, 1)
        RecorderLayer.setKeyboard(win, drawing ? RecorderLayer.KeyboardOnDemand : RecorderLayer.KeyboardNone)
        if (drawing) keys.forceActiveFocus()
    }
    function drop(sid) {
        for (let i = 0; i < strokes.count; ++i)
            if (strokes.get(i).sid === sid) { strokes.remove(i); return }
    }
    Connections {
        target: win.ui
        function onClearCountChanged() { strokes.clear(); win.live = [] }
    }

    // Finished strokes: { sid, pen (colour), pts (JSON [[x, y], …]) }
    ListModel { id: strokes }

    component Stroke: Shape {
        preferredRendererType: Shape.CurveRenderer
        property color ink
        property var points: []
        anchors.fill: parent
        ShapePath {
            strokeColor: ink
            strokeWidth: win.penWidth
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathPolyline { path: points }
        }
    }

    Repeater {
        model: strokes
        delegate: Stroke {
            id: done
            required property int sid
            required property string pen
            required property string pts
            ink: pen
            points: JSON.parse(pts).map(p => Qt.point(p[0], p[1]))
            SequentialAnimation on opacity {
                running: true
                PauseAnimation { duration: 3000 }
                NumberAnimation { to: 0; duration: Theme.durSlow }
                ScriptAction { script: { const sid = done.sid; Qt.callLater(() => win.drop(sid)) } }
            }
        }
    }
    Stroke { ink: win.ui.penColor; points: win.live }

    MouseArea {
        anchors.fill: parent
        enabled: win.drawing
        cursorShape: Qt.CrossCursor
        onPressed: (e) => win.live = [Qt.point(e.x, e.y)]
        onPositionChanged: (e) => {
            if (!pressed || win.live.length === 0) return
            const last = win.live[win.live.length - 1]
            if (Math.abs(e.x - last.x) + Math.abs(e.y - last.y) < 2) return
            win.live = win.live.concat([Qt.point(e.x, e.y)])
        }
        onReleased: {
            let pts = win.live
            if (pts.length === 0) return
            // A click leaves a dot
            if (pts.length === 1) pts = pts.concat([Qt.point(pts[0].x + 0.5, pts[0].y + 0.5)])
            strokes.append({ sid: win.nextId++, pen: String(win.ui.penColor), pts: JSON.stringify(pts.map(p => [p.x, p.y])) })
            win.live = []
        }
    }
    Item {
        id: keys
        focus: true
        Keys.onEscapePressed: win.ui.drawing = false
    }

    Repainter {}
}
