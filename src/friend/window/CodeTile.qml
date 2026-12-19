import QtQuick
import Ferrix.Ui

// A part of the code, to be read out: the number, or one of the pictures.
Rectangle {
    id: tile
    property string number: ""
    property string picture: ""
    readonly property string word: picture !== "" ? Pictures.name(picture) : Pictures.spoken(number)
    readonly property color hue: picture !== "" ? Pictures.hue(picture) : FriendLook.blue
    readonly property real figure: Math.max(70, Math.min(168, height - 132))
    implicitHeight: 300
    radius: FriendLook.heroR
    color: FriendLook.hue(hue).soft
    border.width: 1
    border.color: FriendLook.tileBorder
    Accessible.role: Accessible.StaticText
    Accessible.name: picture !== "" ? word : Say.digits(number)
    Column {
        anchors.centerIn: parent
        spacing: 8
        width: parent.width - 20
        Text {
            visible: tile.picture === ""
            width: parent.width; height: tile.figure
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
            text: Say.digits(tile.number)
            color: FriendLook.hue(FriendLook.blue).ink
            font.family: FriendLook.numberFont; font.pixelSize: Math.round(tile.figure * 0.78); font.weight: Font.Bold
            fontSizeMode: Text.HorizontalFit; minimumPixelSize: 30
            Accessible.ignored: true
        }
        CodePicture { visible: tile.picture !== ""; anchors.horizontalCenter: parent.horizontalCenter; size: tile.figure; picture: tile.picture }
        Text {
            visible: text !== ""
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: tile.word
            color: Theme.c.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(24); font.weight: Font.DemiBold
            wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
            fontSizeMode: Text.Fit; minimumPixelSize: 15
            height: Math.min(implicitHeight, Theme.fs(24) * 2.6)
            Accessible.ignored: true
        }
    }
}
