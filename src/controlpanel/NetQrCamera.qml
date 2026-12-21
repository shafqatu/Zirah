import QtQuick
import QtMultimedia
import Zirah.Ui
import Zirah.ControlPanel

// The camera for Scan a QR code: on only while the sheet's Camera tab shows
// and nothing has been read (NetVpnSheets.qml loads this, and unloads it as
// soon as a code is read, which turns the camera off). Frames go to the
// QrReader; none is saved. Kept apart so Qt Multimedia loads only here.
Item {
    id: cam
    property QrReader reader: null
    readonly property bool hasCamera: devices.videoInputs.length > 0
    // What to say under the picture ("" while it simply looks)
    readonly property string status: !hasCamera ? qsTr("No camera found. Use Part of the screen or Picture file instead.")
                                   : camera.error !== Camera.NoError ? qsTr("The camera didn’t start: %1").arg(camera.errorString)
                                   : ""

    MediaDevices { id: devices }
    CaptureSession {
        camera: Camera {
            id: camera
            active: cam.hasCamera
        }
        videoOutput: output
    }
    VideoOutput {
        id: output
        anchors.fill: parent
        fillMode: VideoOutput.PreserveAspectCrop
    }
    Binding { target: cam.reader; property: "videoSink"; value: cam.hasCamera ? output.videoSink : null; when: cam.reader !== null }
    Component.onDestruction: if (reader) reader.videoSink = null

    // No camera: say so where the picture would be
    Column {
        visible: !cam.hasCamera
        anchors.centerIn: parent
        width: parent.width - 40
        spacing: 10
        PathIcon {
            anchors.horizontalCenter: parent.horizontalCenter
            size: 40; lineWidth: 1.6
            color: Theme.c.mono ? Theme.c.text : "#CBD5E1"
            path: "M4 7h3l2-3h6l2 3h3v12H4z M12 10a3 3 0 1 0 0 6a3 3 0 1 0 0-6z M3 3l18 18"
        }
        Text {
            width: parent.width; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
            text: qsTr("No camera on this computer")
            color: Theme.c.mono ? Theme.c.text : "#E2E8F0"
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }
}
