import QtQuick
import Zirah.Ui
import Zirah.Camera

// The shutter: a blue disc for photos, red for films (a square while filming),
// a stop square during the timer; a dashed ring in QR code mode (it looks by itself).
Item {
    id: sh
    property string mode: "photo"
    property bool ready: true
    property string command: ""            // its command in the window's list (name and key in the tip)
    readonly property bool rec: mode === "video" && CameraApp.recording
    readonly property bool counting: CameraApp.countdown > 0
    width: 76; height: 76
    opacity: ready || mode === "qr" ? 1 : 0.45
    Accessible.role: Accessible.Button
    Accessible.name: mode === "video" ? (rec ? qsTr("Stop filming") : qsTr("Start filming")) : counting ? qsTr("Stop the timer") : qsTr("Take a photo")
    Rectangle {
        anchors.fill: parent
        anchors.topMargin: 3
        radius: width / 2
        color: Tokens.shutterShadow
        visible: sh.mode !== "qr"
    }
    Rectangle {
        anchors.fill: parent
        radius: width / 2
        color: Tokens.mono ? Tokens.monoBg : Theme.c.card
        border.width: sh.mode === "qr" ? 0 : 4
        border.color: Tokens.shutterRing
        visible: sh.mode !== "qr"
        Rectangle {
            anchors.centerIn: parent
            width: sh.rec || sh.counting ? 28 : 58; height: width
            radius: sh.rec || sh.counting ? (Tokens.square ? 0 : 6) : width / 2
            color: sh.mode === "video" ? Tokens.shutterRec : Tokens.shutterFill
            Behavior on width { NumberAnimation { duration: Theme.durFast } }
        }
    }
    // QR code: it reads by itself; a dashed ring with the code mark
    Repeater {
        model: sh.mode === "qr" ? 24 : 0
        Rectangle {
            required property int index
            readonly property real a: index / 24 * 2 * Math.PI
            x: sh.width / 2 + Math.cos(a) * 34 - 3; y: sh.height / 2 + Math.sin(a) * 34 - 3
            width: 6; height: 3; radius: 1.5
            rotation: a * 180 / Math.PI + 90
            color: Tokens.accent
        }
    }
    PathIcon { visible: sh.mode === "qr"; anchors.centerIn: parent; size: 22; lineWidth: 2; path: "M4 4h6v6H4z M14 4h6v6h-6z M4 14h6v6H4z M14 14h2v2h-2z M18 18h2v2h-2z"; color: Tokens.accent }
    MouseArea {
        id: shutterMouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: sh.ready && sh.mode !== "qr"
        cursorShape: Qt.PointingHandCursor
        onClicked: CameraApp.takeFor !== "" ? (CameraApp.timer > 0 && !sh.counting ? CameraApp.shutter() : CameraApp.takeAndHandOver()) : CameraApp.shutter()
    }
    HoverTip { target: sh; hovered: shutterMouse.containsMouse; command: sh.command; text: sh.Accessible.name }
}
