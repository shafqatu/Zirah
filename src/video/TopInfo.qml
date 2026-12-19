import QtQuick
import Ferrix.Ui
import Ferrix.Video

// Over the top of the video while the controls show: what's playing (the
// show, the season and episode, read from the file's name), and small badges
// for the picture and the sound (4K · HDR, 5.1).
Item {
    id: top
    required property var player
    property string title: ""
    property string subtitle: ""
    property var badges: []
    height: 86

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0.62) }
            GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 0) }
        }
    }
    Column {
        x: 18; y: 14
        width: parent.width - badgeRow.width - 50
        spacing: 2
        Text {
            width: parent.width
            elide: Text.ElideRight
            text: top.title
            color: Tokens.overInk
            font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold
        }
        Text {
            width: parent.width
            visible: text !== ""
            elide: Text.ElideRight
            text: top.subtitle
            color: Tokens.overMuted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    Row {
        id: badgeRow
        anchors.right: parent.right; anchors.rightMargin: 16
        y: 15
        spacing: 6
        Repeater {
            model: top.badges
            delegate: Rectangle {
                required property var modelData
                width: badgeText.implicitWidth + 12; height: 20
                radius: Tokens.square ? 0 : 4
                color: modelData.warm ? Tokens.loop : Tokens.badgeBg
                border.width: 1; border.color: modelData.warm ? Tokens.loop : Tokens.badgeBorder
                Text {
                    id: badgeText
                    anchors.centerIn: parent
                    text: modelData.text
                    color: modelData.warm ? Tokens.loopInk : Tokens.badgeInk
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold; font.letterSpacing: 0.3
                }
            }
        }
    }
}
