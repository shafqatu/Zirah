import QtQuick
import Zirah.Ui
import Zirah.Video
import "VideoIcons.js" as Icons

// Opening a video watched before: carry on where you stopped, or start over.
Rectangle {
    id: card
    required property var player
    readonly property var resume: VideoApp.resume
    visible: resume.position !== undefined
    width: 330; height: 86
    radius: Tokens.square ? 0 : 12
    color: Tokens.cardBg
    border.width: 1; border.color: Tokens.cardBorder
    Rectangle {
        id: thumb
        x: 10; y: 10; width: 117; height: 66
        radius: Tokens.square ? 0 : 6
        color: "#111111"
        clip: true
        Image {
            anchors.fill: parent
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            source: card.visible && !card.player.isWeb ? VideoApp.thumbUrl(card.player.path, card.resume.position, 192) : ""
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 3; color: Qt.rgba(0, 0, 0, 0.5) }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width * (card.player.duration > 0 ? card.resume.position / card.player.duration : 0); height: 3; color: Tokens.mono ? "#FFFFFF" : "#EF4444" }
    }
    Column {
        x: thumb.x + thumb.width + 12; y: 12
        width: parent.width - x - 10
        spacing: 8
        Text {
            width: parent.width
            text: qsTr("Carry on from %1?").arg(card.resume.label || "")
            color: Tokens.cardInk
            font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
        }
        Row {
            spacing: 6
            Rectangle {
                width: carry.implicitWidth + 22; height: 28
                radius: Tokens.square ? 0 : 7
                color: Tokens.mono ? "#000000" : "#FFFFFF"
                Text { id: carry; anchors.centerIn: parent; text: qsTr("Carry on"); color: Tokens.mono ? "#FFFFFF" : "#0B0F19"; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Accessible.role: Accessible.Button; Accessible.name: qsTr("Carry on")
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: VideoApp.carryOn() }
            }
            Rectangle {
                width: over.implicitWidth + 22; height: 28
                radius: Tokens.square ? 0 : 7
                color: "transparent"
                border.width: 1; border.color: Tokens.cardBorder
                Text { id: over; anchors.centerIn: parent; text: qsTr("Start over"); color: Tokens.cardInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                Accessible.role: Accessible.Button; Accessible.name: qsTr("Start over")
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: VideoApp.startOver() }
            }
        }
    }
}
