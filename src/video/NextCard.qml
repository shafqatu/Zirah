import QtQuick
import Ferrix.Ui
import Ferrix.Video
import "VideoIcons.js" as Icons

// At the end of a video, the next one in the folder starts after eight
// seconds, unless you cancel.
Rectangle {
    id: card
    property int seconds: 0
    readonly property var nextOne: VideoApp.playlistIndex >= 0 && VideoApp.playlistIndex + 1 < VideoApp.playlist.length ? VideoApp.playlist[VideoApp.playlistIndex + 1] : null
    signal cancelled()
    visible: seconds > 0 && nextOne !== null
    width: 360; height: 104
    radius: Tokens.square ? 0 : 12
    color: Tokens.cardBg
    border.width: 1; border.color: Tokens.cardBorder
    Rectangle {
        id: thumb
        x: 10; y: 10; width: 96; height: 54
        radius: Tokens.square ? 0 : 6
        color: "#111111"
        clip: true
        Image {
            anchors.fill: parent
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            source: card.nextOne ? VideoApp.thumbUrl(card.nextOne.path, Math.min(60, (card.nextOne.duration || 600) * 0.1), 192) : ""
        }
        // The countdown as a ring
        Rectangle {
            anchors.centerIn: parent
            width: 30; height: 30; radius: 15
            color: Qt.rgba(0, 0, 0, 0.55)
            Text { anchors.centerIn: parent; text: card.seconds; color: "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
        }
    }
    Column {
        x: thumb.x + thumb.width + 12; y: 12
        width: parent.width - x - 10
        spacing: 2
        Text { text: card.seconds === 1 ? qsTr("Next, in 1 second") : qsTr("Next, in %1 seconds").arg(card.seconds); color: Tokens.cardMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
        Text {
            width: parent.width; elide: Text.ElideRight
            text: card.nextOne ? (card.nextOne.number > 0 ? qsTr("Episode %1 · %2").arg(card.nextOne.number).arg(card.nextOne.name) : card.nextOne.name) : ""
            color: Tokens.cardInk
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold
        }
        Text {
            text: card.nextOne && card.nextOne.duration > 0 ? VideoApp.clock(card.nextOne.duration) + (card.nextOne.watched > 0.01 ? qsTr(" · started before") : qsTr(" · not started")) : ""
            color: Tokens.cardMuted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 10
        anchors.bottom: parent.bottom; anchors.bottomMargin: 10
        spacing: 6
        Rectangle {
            width: cancelText.implicitWidth + 22; height: 26
            radius: Tokens.square ? 0 : 7
            color: "transparent"; border.width: 1; border.color: Tokens.cardBorder
            Text { id: cancelText; anchors.centerIn: parent; text: qsTr("Cancel"); color: Tokens.cardInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            Accessible.role: Accessible.Button; Accessible.name: qsTr("Cancel")
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: card.cancelled() }
        }
        Rectangle {
            width: nowRow.implicitWidth + 22; height: 26
            radius: Tokens.square ? 0 : 7
            color: Tokens.mono ? "#000000" : "#FFFFFF"
            Row {
                id: nowRow
                anchors.centerIn: parent; spacing: 5
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2.6; path: Icons.play; color: Tokens.mono ? "#FFFFFF" : "#0B0F19" }
                Text { text: qsTr("Play now"); color: Tokens.mono ? "#FFFFFF" : "#0B0F19"; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            }
            Accessible.role: Accessible.Button; Accessible.name: qsTr("Play now")
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: VideoApp.next() }
        }
    }
}
