import QtQuick
import Zirah.Ui
import Zirah.Recorder
import "RecorderIcons.js" as Icons

// The bar floating at the bottom of the stage while recording: Marker, the
// big red Record/Pause button, and Done.
Rectangle {
    id: bar
    readonly property string recState: Recorder.state
    readonly property bool live: recState === "recording" || recState === "paused"
    height: 70
    radius: Tokens.barRadius
    color: Tokens.barBg
    border.width: 1; border.color: Tokens.barBorder
    // The classic themes' bevel, Mono's hard shadow
    Rectangle { visible: Tokens.classic; anchors.fill: parent; anchors.margins: 1; color: "transparent"; border.width: 1; border.color: Theme.t.bevelLight }
    Rectangle { visible: Tokens.mono; z: -1; x: 3; y: 3; width: parent.width; height: parent.height; color: Tokens.monoInk }

    Row {
        anchors.centerIn: parent
        spacing: 18
        BarButton {
            anchors.verticalCenter: parent.verticalCenter
            icon: Icons.flag; text: qsTr("Marker"); tip: qsTr("Add a marker (M)"); command: "addMarker"
            onClicked: Recorder.addMarker()
        }
        RecordButton {
            anchors.verticalCenter: parent.verticalCenter
            recording: bar.recState === "recording"
            enabled: bar.recState !== "saving"
            command: bar.live ? "pauseRecording" : "record"
            tip: bar.recState === "recording" ? qsTr("Pause (Space)") : bar.recState === "paused" ? qsTr("Resume (Space)") : qsTr("Record (R)")
            onClicked: bar.recState === "countdown" ? Recorder.cancel() : Recorder.togglePause()
        }
        BarButton {
            anchors.verticalCenter: parent.verticalCenter
            icon: Icons.stop; filledIcon: true; text: qsTr("Done"); tip: qsTr("Stop and keep (S)"); command: "stop"
            onClicked: Recorder.stop()
        }
    }
}
