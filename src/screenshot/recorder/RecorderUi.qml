import QtQuick
import Zirah.Ui

// What shows on the screen while recording (the canvas board
// "ScreenshotRecord", step Recording): the recording bar and the frame
// around a recorded area (both left out of the recording: their namespaces
// start with zirah-capture-hidden), drawing on the screen and the camera
// bubble (both recorded). The app declares this once, anywhere:
//     RecorderUi {}
// Each piece is its own layer-shell surface, made when the recording starts
// and gone when it ends.
Item {
    id: recorderUi
    visible: false

    // Shared by the bar and the surfaces (and handy for the app: e.g. a
    // shortcut that switches drawing on is `rrecorderUi.shared.drawing = true`)
    readonly property RecordingState shared: RecordingState {}
    readonly property bool live: shared.live
    // The app opens the trim window itself on Recorder.finished (SPEC); set
    // this to have it opened from here instead.
    property bool opensTrimWindow: false

    Loader { active: recorderUi.live; sourceComponent: Component { RecordingBar { ui: recorderUi.shared } } }
    Loader { active: recorderUi.live && Recorder.kind === "area"; sourceComponent: Component { RecordingFrame { ui: recorderUi.shared } } }
    // Made the first time drawing is switched on, then kept until the end
    // (a layer surface is mapped once and stays: see docs/design.md).
    Loader { active: recorderUi.live && recorderUi.shared.everDrawn; sourceComponent: Component { DrawOnScreen { ui: recorderUi.shared } } }
    Loader { active: recorderUi.live && recorderUi.shared.camera; sourceComponent: Component { CameraBubble { ui: recorderUi.shared } } }

    Component { id: trimWindow; TrimWindow {} }
    // Open windows are held here: an object made by createObject(null) with
    // nothing pointing at it may be collected while it is still shown.
    property var trimWindows: []
    function openTrim(path) {
        const w = trimWindow.createObject(null, { source: path })
        if (!w) return null
        trimWindows = trimWindows.concat([w])
        w.closing.connect(() => {
            trimWindows = trimWindows.filter(x => x !== w)
            Qt.callLater(() => w.destroy())
        })
        w.show()
        return w
    }
    Connections {
        target: Recorder
        function onFinished(path) { if (recorderUi.opensTrimWindow) recorderUi.openTrim(path) }
    }
}
