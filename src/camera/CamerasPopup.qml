import QtQuick
import Zirah.Ui
import Zirah.Camera
import "CamIcons.js" as Icons

// The cameras: each with a picture, where it is and what it does. The one in
// use shows live; infrared cameras (Windows Hello's) are listed, never used.
Rectangle {
    id: pop
    signal picked(string name)
    signal dismissed()
    width: 330
    height: col.implicitHeight + 24
    radius: Tokens.square ? 0 : 12
    color: Theme.t.popSolid
    border.width: 1; border.color: Theme.t.popBorder
    Rectangle { visible: !Tokens.square && !Tokens.mono; z: -1; anchors.fill: parent; anchors.topMargin: 6; radius: parent.radius; color: Qt.rgba(0, 0, 0, Tokens.dark ? 0.5 : 0.18) }
    MouseArea { anchors.fill: parent }   // clicks stay on the card
    Column {
        id: col
        x: 12; y: 12; width: parent.width - 24
        spacing: 8
        Item {
            width: parent.width; height: 18
            Text { text: qsTr("Cameras"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
            Text { anchors.right: parent.right; text: qsTr("%1 found").arg(CameraApp.cameras.length); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
        }
        Repeater {
            model: CameraApp.cameras
            delegate: Rectangle {
                id: row
                required property var modelData
                readonly property bool on: modelData.name === CameraApp.camera
                readonly property bool ir: modelData.infrared === true
                width: col.width; height: 62
                radius: Tokens.r
                color: on ? Tokens.toolOnBg : (rowMouse.containsMouse && !ir ? Tokens.hover : "transparent")
                border.width: on ? 2 : 1; border.color: on ? Tokens.accent : Tokens.cardBorder
                opacity: ir ? 0.6 : 1
                Rectangle {
                    id: thumb
                    x: 6; anchors.verticalCenter: parent.verticalCenter
                    width: 80; height: 46; radius: Tokens.smallR; clip: true
                    color: row.ir ? Theme.c.card : "#1E2433"
                    CameraView {
                        anchors.fill: parent
                        visible: row.on && CameraApp.demo.step === undefined && CameraApp.state === "live"
                        id: popView
                        live: true
                        mirrored: CameraApp.flip
                        transform: Scale { origin.x: popView.width / 2; xScale: popView.mirrored ? -1 : 1 }
                    }
                    Image { anchors.fill: parent; visible: CameraApp.demo.step !== undefined && !!row.modelData.scene; fillMode: Image.PreserveAspectCrop; source: row.modelData.scene ? "file://" + row.modelData.scene : ""; sourceSize.width: 160 }
                    PathIcon {
                        anchors.centerIn: parent
                        visible: !(row.on && CameraApp.state === "live") && !(CameraApp.demo.step !== undefined && row.modelData.scene)
                        size: 20; lineWidth: 2; path: Icons.camera; color: "#94A3B8"
                    }
                }
                Column {
                    anchors.left: thumb.right; anchors.leftMargin: 10
                    anchors.right: radio.left; anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text { width: parent.width; elide: Text.ElideRight; text: row.modelData.label; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
                    Text { width: parent.width; elide: Text.ElideRight; text: row.modelData.sub || ""; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
                    Row {
                        spacing: 4
                        Repeater {
                            model: row.modelData.tags || (row.on && CameraApp.sizeText ? [CameraApp.sizeText] : [])
                            delegate: Rectangle {
                                required property var modelData
                                height: 15; width: tagText.implicitWidth + 10; radius: Tokens.square ? 0 : 4
                                color: Tokens.toolOnBg
                                Text { id: tagText; anchors.centerIn: parent; text: modelData; color: Tokens.accent; font.family: Theme.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.DemiBold }
                            }
                        }
                    }
                }
                Rectangle {
                    id: radio
                    anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                    width: 16; height: 16; radius: 8
                    color: "transparent"
                    border.width: row.on ? 5 : 1.5; border.color: row.on ? Tokens.accent : Theme.c.muted
                }
                MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; enabled: !row.ir; cursorShape: Qt.PointingHandCursor; onClicked: pop.picked(row.modelData.name) }
            }
        }
        Text {
            visible: CameraApp.cameras.length === 0
            width: parent.width; wrapMode: Text.WordWrap
            text: qsTr("No camera found. A USB camera shows up here as soon as it's plugged in.")
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        }
        Text {
            width: parent.width; wrapMode: Text.WordWrap
            text: qsTr("A tablet's back camera shows here as “Back camera”. Cameras built into new laptops (Intel's IPU6) work through libcamera; pictures may be softer than on Windows.")
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); lineHeight: 1.15
        }
    }
}
