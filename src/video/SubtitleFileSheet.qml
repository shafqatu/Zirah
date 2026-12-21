import QtQuick
import Zirah.Ui
import Zirah.Video
import "VideoIcons.js" as Icons

// Adding a subtitle file: the ones beside the video (and in a Subs folder
// there), then the ones in Downloads.
Item {
    id: sheet
    signal closed()
    signal chosen(string path)
    readonly property var c: Theme.c
    readonly property var t: Theme.t
    property var files: []
    function open() { files = VideoApp.subtitleFiles(); visible = true }
    Rectangle { anchors.fill: parent; color: sheet.t.ovBg; MouseArea { anchors.fill: parent; onClicked: sheet.closed() } }
    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 40, 480); height: Math.min(parent.height - 40, Math.max(180, list.contentHeight + 84))
        radius: sheet.c.radius
        color: Qt.color(sheet.t.cBg).a < 0.95 ? sheet.t.cSolid : sheet.t.cBg
        border.width: 1; border.color: sheet.t.popBorder
        clip: true
        MouseArea { anchors.fill: parent }
        Text { x: 18; y: 16; text: qsTr("Add subtitles"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.Bold }
        IconButton { anchors.right: parent.right; anchors.rightMargin: 10; y: 10; icon: Icons.close; tip: qsTr("Close"); size: 30; iconSize: 15; ink: sheet.c.muted; hoverBg: sheet.c.hover; onClicked: sheet.closed() }
        ListView {
            id: list
            x: 12; y: 52; width: parent.width - 24; height: parent.height - 64
            clip: true
            model: sheet.files
            delegate: Rectangle {
                required property var modelData
                width: list.width; height: 40
                radius: Tokens.smallR
                color: fm.containsMouse ? sheet.c.hover : "transparent"
                Column {
                    x: 10; anchors.verticalCenter: parent.verticalCenter
                    Text { width: list.width - 20; elide: Text.ElideMiddle; text: modelData.name; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5) }
                    Text { text: qsTr("in %1").arg(modelData.where); color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11) }
                }
                Accessible.role: Accessible.ListItem; Accessible.name: modelData.name
                MouseArea { id: fm; anchors.fill: parent; hoverEnabled: true; onClicked: sheet.chosen(modelData.path) }
            }
            Text {
                visible: sheet.files.length === 0
                y: 20; width: list.width; wrapMode: Text.WordWrap; horizontalAlignment: Text.AlignHCenter
                text: qsTr("No subtitle files beside the video or in Downloads. Put the .srt (or .ass, .vtt) file there and try again.")
                color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
    }
}
