import QtQuick
import Zirah.Ui

// What the recording bar and the surfaces share while recording: drawing
// on or off, the pen, the camera bubble, and where the recorded area lies
// on its screen. One lives in RecorderUi; each surface gets it as `ui`.
QtObject {
    id: shared

    property bool drawing: false
    property color penColor: defaultPen
    readonly property color defaultPen: Theme.t.style === "mono" ? (Theme.dark ? "#FFFFFF" : "#000000") : "#DC2626"
    property int clearCount: 0              // the bar's Clear bumps it
    property bool camera: false
    property string cameraSize: "M"         // S, M, L
    property point cameraAt: Qt.point(-1, -1)   // where the bubble was left (screen coordinates)

    readonly property bool live: Recorder.recording && !Recorder.starting && Recorder.frameSize.width > 0
    readonly property rect area: Recorder.area
    readonly property string screenName: Recorder.outputName !== "" ? Recorder.outputName
        : RecorderLayer.screenAt(area.x + area.width / 2, area.y + area.height / 2)
    readonly property rect screen: RecorderLayer.screenRect(screenName)
    // The recorded area on its screen, in that screen's coordinates
    readonly property rect local: {
        const x0 = Math.max(area.x, screen.x), y0 = Math.max(area.y, screen.y)
        const x1 = Math.min(area.x + area.width, screen.x + screen.width)
        const y1 = Math.min(area.y + area.height, screen.y + screen.height)
        return Qt.rect(x0 - screen.x, y0 - screen.y, Math.max(1, x1 - x0), Math.max(1, y1 - y0))
    }
    // The drawing surface is made the first time drawing is switched on
    property bool everDrawn: false
    onDrawingChanged: if (drawing) everDrawn = true
    onLiveChanged: {
        if (live) return
        drawing = false; everDrawn = false; camera = false; clearCount = 0
        penColor = Qt.binding(() => shared.defaultPen)
        cameraAt = Qt.point(-1, -1)
    }
}
