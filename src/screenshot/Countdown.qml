import QtQuick
import Zirah.Ui

// The timer counting down. The rest of the screen is live meanwhile (open the
// menu you want in the picture); only this card takes clicks.
Item {
    id: cd
    readonly property var t: Theme.t
    width: 200
    height: 176
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Taking the picture in %1 seconds").arg(ScreenshotApp.countdown)

    Glass { anchors.fill: parent; kind: "pop"; fill: Look.panel }
    Column {
        anchors.centerIn: parent
        spacing: 10
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: ScreenshotApp.countdown
            color: cd.t.text
            font.family: cd.t.font
            font.pixelSize: Theme.fs(56)
            font.weight: Font.DemiBold
            font.features: { "tnum": 1 }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: ScreenshotApp.mode === "record" ? qsTr("Recording starts…") : qsTr("Taking the picture…")
            color: cd.t.muted
            font.family: cd.t.font
            font.pixelSize: Theme.fs(12)
        }
        FButton {
            anchors.horizontalCenter: parent.horizontalCenter
            height: 30
            text: qsTr("Cancel")
            font.weight: Font.Normal
            onClicked: ScreenshotApp.cancel()
        }
    }
}
