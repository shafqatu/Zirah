import QtQuick
import Zirah.Ui

// The recorder's windows on their own, for pictures in every theme
// (zirah-recorder-ui-test). mode "trim" opens the trim window on `file`;
// mode "rec" starts a test recording so the bar, the frame, the drawing
// surface and the camera bubble show.
Item {
    id: root
    property string themeName: "Frosted"
    property bool dark: false
    property string mode: "trim"
    property string file: ""

    Binding { target: Theme; property: "name"; value: root.themeName }
    Binding { target: Theme; property: "night"; value: root.dark }
    Binding { target: Theme; property: "level"; value: "Basic" }

    RecorderUi { id: rui }

    Component.onCompleted: {
        if (mode === "trim") rui.openTrim(file)
        else Recorder.start({ kind: "area", rect: { x: 60, y: 120, w: 640, h: 400 }, fps: 30 })
    }
    Connections {
        target: Recorder
        function onStarted() {
            rui.shared.drawing = true
            rui.shared.camera = true
        }
    }
}
