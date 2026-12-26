import QtQuick
import Zirah.Ui
import Zirah.Camera

// The side panel's rows, opened: how films are made (WebM VP9 or AV1, the
// size) and which microphone films hear. Photos are JPEG at the camera's size.
Rectangle {
    id: pp
    property string which: ""
    signal dismissed()
    width: 280
    height: col.implicitHeight + 24
    radius: Tokens.square ? 0 : 12
    color: Theme.t.popSolid
    border.width: 1; border.color: Theme.t.popBorder
    MouseArea { anchors.fill: parent }
    Column {
        id: col
        x: 12; y: 12; width: parent.width - 24
        spacing: 8
        Text {
            text: ({ photos: qsTr("Photos"), films: qsTr("Films"), sound: qsTr("Sound for films") })[pp.which] || ""
            color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold
        }
        Text {
            visible: pp.which === "photos"
            width: parent.width; wrapMode: Text.WordWrap
            text: qsTr("JPEG at the camera's own size (%1), with the camera's name and the time. No location is ever written. HEIC or AVIF photos aren't offered: not every computer opens them.").arg(CameraApp.photoText)
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        }
        Segmented {
            visible: pp.which === "films"
            options: [{ label: qsTr("WebM · VP9"), value: "vp9" }].concat(CameraApp.codecs.indexOf("av1") >= 0 ? [{ label: qsTr("WebM · AV1"), value: "av1" }] : [])
            current: CameraApp.codec
            onPicked: (v) => CameraApp.codec = v
        }
        Segmented {
            visible: pp.which === "films"
            options: [{ label: "1080p", value: 1080 }, { label: "720p", value: 720 }, { label: "480p", value: 480 }]
            current: CameraApp.filmHeight
            onPicked: (v) => CameraApp.filmHeight = v
        }
        Text {
            visible: pp.which === "films"
            width: parent.width; wrapMode: Text.WordWrap
            text: CameraApp.codec === "av1" ? qsTr("AV1 makes smaller files but needs a fast computer to film live. It plays in Firefox, Chrome, Windows and newer phones.")
                                             : qsTr("VP9 and Opus: free of patent fees; they play in Firefox, Chrome, Android and Windows. About 25 MB a minute at 1080p.")
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        }
        Repeater {
            model: pp.which === "sound" ? [{ name: "-", label: qsTr("No sound") }, { name: "", label: qsTr("The usual microphone") }].concat(CameraApp.microphones) : []
            delegate: Rectangle {
                required property var modelData
                readonly property bool on: modelData.name === "-" ? !CameraApp.sound : CameraApp.sound && CameraApp.microphone === modelData.name
                width: col.width; height: 30; radius: Tokens.smallR
                color: on ? Tokens.toolOnBg : (m.containsMouse ? Tokens.hover : "transparent")
                Text { x: 10; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 20; elide: Text.ElideRight; text: modelData.label; color: parent.on ? Tokens.accent : Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: parent.on ? Font.Bold : Font.Normal }
                MouseArea {
                    id: m; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { if (modelData.name === "-") CameraApp.sound = false; else { CameraApp.sound = true; CameraApp.microphone = modelData.name } }
                }
            }
        }
        FButton {
            id: doneButton
            text: qsTr("Done"); onClicked: pp.dismissed()
            HoverHandler { id: doneButtonHover }
            HoverTip { target: doneButton; hovered: doneButtonHover.hovered; text: qsTr("Done") + " (Esc)" }
        }
    }
}
