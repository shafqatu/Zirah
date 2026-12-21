import QtQuick
import Zirah.Ui
import Zirah.Video
import "VideoIcons.js" as Icons

// Opening a video or some music: the usual places on the left, the folder's
// folders and media files on the right.
Item {
    id: sheet
    signal closed()
    signal chosen(string path)
    readonly property var c: Theme.c
    readonly property var t: Theme.t
    property string folder: ""
    property var entries: []
    function open() {
        const places = VideoApp.places()
        const last = VideoApp.settings.lastFolder
        go(last && last !== "" ? last : (places.length ? places[0].path : "/"))
        visible = true
    }
    function go(path) { folder = path; entries = VideoApp.listFolder(path) }
    Rectangle { anchors.fill: parent; color: sheet.t.ovBg; MouseArea { anchors.fill: parent; onClicked: sheet.closed() } }
    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 40, 760); height: Math.min(parent.height - 40, 520)
        radius: sheet.c.radius
        color: Qt.color(sheet.t.cBg).a < 0.95 ? sheet.t.cSolid : sheet.t.cBg
        border.width: 1; border.color: sheet.t.popBorder
        clip: true
        MouseArea { anchors.fill: parent }
        Text { x: 18; y: 16; text: qsTr("Open"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.Bold }
        Text { x: 80; y: 20; width: parent.width - 140; elide: Text.ElideMiddle; text: sheet.folder; color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
        IconButton { anchors.right: parent.right; anchors.rightMargin: 10; y: 10; icon: Icons.close; tip: qsTr("Close"); size: 30; iconSize: 15; ink: sheet.c.muted; hoverBg: sheet.c.hover; onClicked: sheet.closed() }
        Column {
            x: 12; y: 54; width: 160
            spacing: 2
            Repeater {
                model: VideoApp.places()
                delegate: Rectangle {
                    required property var modelData
                    width: 160; height: 30
                    radius: Tokens.smallR
                    color: sheet.folder === modelData.path ? sheet.c.selBg : (pm.containsMouse ? sheet.c.hover : "transparent")
                    Text { x: 10; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 20; elide: Text.ElideRight; text: modelData.name; color: sheet.folder === modelData.path ? sheet.c.selText : sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5) }
                    Accessible.role: Accessible.ListItem; Accessible.name: modelData.name
                    MouseArea { id: pm; anchors.fill: parent; hoverEnabled: true; onClicked: sheet.go(modelData.path) }
                }
            }
        }
        ListView {
            id: list
            x: 184; y: 54; width: parent.width - 196; height: parent.height - 66
            clip: true
            model: sheet.entries
            boundsBehavior: Flickable.StopAtBounds
            header: Rectangle {
                width: list.width; height: sheet.folder !== "/" ? 30 : 0; visible: height > 0
                color: hm.containsMouse ? sheet.c.hover : "transparent"; radius: Tokens.smallR
                Row { x: 8; anchors.verticalCenter: parent.verticalCenter; spacing: 8
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2; path: Icons.back; color: sheet.c.muted }
                    Text { text: qsTr("Up a folder"); color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5) } }
                Accessible.role: Accessible.Button; Accessible.name: qsTr("Up a folder")
                MouseArea { id: hm; anchors.fill: parent; hoverEnabled: true; onClicked: sheet.go(VideoApp.folderOf(sheet.folder)) }
            }
            delegate: Rectangle {
                required property var modelData
                width: list.width; height: 32
                radius: Tokens.smallR
                color: em.containsMouse ? sheet.c.hover : "transparent"
                Row {
                    x: 8; anchors.verticalCenter: parent.verticalCenter; spacing: 9
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 1.9; path: modelData.folder ? Icons.folder : (modelData.audio ? Icons.audio : Icons.film); color: modelData.folder ? sheet.c.accent : sheet.c.muted }
                    Text { width: list.width - 60; elide: Text.ElideMiddle; text: modelData.name; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5) }
                }
                Accessible.role: Accessible.ListItem; Accessible.name: modelData.folder ? qsTr("Folder %1").arg(modelData.name) : modelData.name
                MouseArea { id: em; anchors.fill: parent; hoverEnabled: true; onClicked: modelData.folder ? sheet.go(modelData.path) : sheet.chosen(modelData.path) }
            }
            Text {
                visible: sheet.entries.length === 0
                y: 40; width: list.width; horizontalAlignment: Text.AlignHCenter
                text: qsTr("No videos or music here")
                color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
    }
}
