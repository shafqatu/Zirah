import QtQuick
import Zirah.Ui
import Zirah.Audio
import "AudioIcons.js" as Icons

// A cover: the picture the scanner made (its corners rounded by the picture
// provider, so no shader is needed), or a note on a soft colour when the song
// has none; a badge (Hi-Res, Lossless, DSD) in its corner if asked, and the
// little bars on the album playing now.
Item {
    id: cover
    property string source: ""            // image://audioart/<key>/<size>
    property string badge: ""
    property real radius: Tokens.coverR
    property bool playing: false
    implicitWidth: 120
    implicitHeight: 120
    readonly property int pixels: width > 150 ? 512 : 128

    Rectangle {
        anchors.fill: parent
        radius: cover.radius
        visible: img.status !== Image.Ready
        color: Tokens.mono ? "#FFFFFF" : Theme.t.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.06)
        border.width: Tokens.mono ? 1 : 0
        border.color: "#000000"
        PathIcon {
            anchors.centerIn: parent
            size: Math.max(16, Math.min(64, cover.width * 0.34))
            lineWidth: 1.4
            path: Icons.note
            color: Tokens.muted
        }
    }
    Image {
        id: img
        anchors.fill: parent
        source: cover.source === "" ? "" : cover.source.replace(/\/(128|512)$/, "/" + cover.pixels)
                                           + (cover.radius > 0 ? "/r" + Math.round(cover.radius / Math.max(1, cover.width) * 1000) : "")
        sourceSize: Qt.size(Math.min(512, Math.ceil(cover.width * 2)), Math.min(512, Math.ceil(cover.height * 2)))
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        smooth: true
        mipmap: true
    }
    Rectangle {
        visible: Tokens.mono && img.status === Image.Ready
        anchors.fill: parent
        color: "transparent"
        border.width: 1; border.color: "#000000"
    }
    Rectangle {
        visible: cover.badge !== ""
        x: 8; y: parent.height - height - 8
        height: 18; width: badgeText.implicitWidth + 12
        radius: Tokens.square ? 0 : 4
        color: Tokens.coverBadgeBg
        Text {
            id: badgeText
            anchors.centerIn: parent
            text: cover.badge
            color: Tokens.coverBadgeInk
            font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold
        }
    }
    Rectangle {
        visible: cover.playing
        width: 28; height: 28; radius: 14
        anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 8
        color: "#FFFFFF"
        border.width: Tokens.mono ? 1 : 0; border.color: "#000000"
        PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2.2; path: Icons.bars; color: "#0F172A" }
    }
}
