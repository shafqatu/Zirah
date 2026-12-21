import QtQuick
import Zirah.Ui
import Zirah.Video

// Up next: the rest of the folder as a list, in episode order, each with a
// picture from inside it and how much has been watched; whether the next one
// starts by itself; and this video's chapters, each with its picture.
SidePanel {
    id: panel
    required property var player
    title: qsTr("Up next")
    note: VideoApp.playlist.length > 0 ? (VideoApp.playlist.length === 1 ? qsTr("%1 · 1 video") : qsTr("%1 · %2 videos")).arg(VideoApp.folderName).arg(VideoApp.playlist.length) : ""

    Column {
        width: parent.width
        spacing: 3
        Repeater {
            model: VideoApp.playlist
            delegate: Rectangle {
                id: entry
                required property var modelData
                required property int index
                readonly property bool current: index === VideoApp.playlistIndex
                readonly property bool nextOne: index === VideoApp.playlistIndex + 1
                width: parent.width; height: 52
                radius: Tokens.smallR
                color: current ? Tokens.sideAccentSoft : (mouse.containsMouse ? Theme.t.sideHover : "transparent")
                border.width: current && Tokens.mono ? 1 : 0; border.color: "#000000"
                Rectangle {
                    id: thumbBox
                    x: 5; anchors.verticalCenter: parent.verticalCenter
                    width: 72; height: 41
                    radius: Tokens.square ? 0 : 4
                    color: "#1F2937"
                    clip: true
                    Image {
                        anchors.fill: parent
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        visible: !entry.modelData.audio
                        source: entry.modelData.audio ? "" : VideoApp.thumbUrl(entry.modelData.path, Math.min(60, (entry.modelData.duration || 600) * 0.1), 160)
                    }
                    // How much has been watched
                    Rectangle { visible: entry.modelData.watched > 0.01; anchors.bottom: parent.bottom; width: parent.width; height: 3; color: Qt.rgba(0, 0, 0, 0.5) }
                    Rectangle { visible: entry.modelData.watched > 0.01; anchors.bottom: parent.bottom; width: parent.width * entry.modelData.watched; height: 3; color: Tokens.mono ? "#FFFFFF" : "#EF4444" }
                }
                Column {
                    x: thumbBox.x + thumbBox.width + 9; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 8
                    spacing: 1
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: entry.modelData.number > 0 ? entry.modelData.number + " · " + entry.modelData.name : entry.modelData.name
                        color: Tokens.sideText
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: entry.current ? Font.Bold : Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        color: entry.current ? Tokens.sideAccent : Tokens.sideMuted
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                        text: {
                            const d = entry.modelData.duration > 0 ? VideoApp.clock(entry.modelData.duration) : ""
                            if (entry.current) return qsTr("Playing · %1 of %2").arg(VideoApp.clock(panel.player.position)).arg(VideoApp.clock(panel.player.duration))
                            if (entry.modelData.watched >= 0.98) return qsTr("Watched")
                            if (entry.modelData.watched > 0.01) return qsTr("%1 · stopped at %2").arg(d).arg(VideoApp.clock(entry.modelData.watched * entry.modelData.duration))
                            if (entry.nextOne) return d !== "" ? qsTr("Next · %1").arg(d) : qsTr("Next")
                            return d
                        }
                    }
                }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Play %1").arg(entry.modelData.name)
                Accessible.onPressAction: VideoApp.playIndex(entry.index)
                MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: VideoApp.playIndex(entry.index) }
            }
        }
        Text {
            visible: VideoApp.playlist.length === 0
            width: parent.width
            wrapMode: Text.WordWrap
            text: qsTr("The other videos in this video's folder show here, in order.")
            color: Tokens.sideMuted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    PanelSwitch {
        label: qsTr("Play the next one by itself")
        detail: qsTr("After eight seconds, which you can cancel")
        checked: VideoApp.settings.autoNext === true
        onToggled: (on) => VideoApp.set("autoNext", on)
    }

    PanelTitle { visible: panel.player.chapters.length > 0; text: qsTr("Chapters in this video") }
    Column {
        width: parent.width
        spacing: 2
        Repeater {
            model: panel.player.chapters
            delegate: Rectangle {
                id: ch
                required property var modelData
                required property int index
                readonly property bool current: index === panel.player.chapter
                width: parent.width; height: 34
                radius: Tokens.smallR
                color: current ? Tokens.sideAccentSoft : (cmouse.containsMouse ? Theme.t.sideHover : "transparent")
                Rectangle {
                    x: 5; anchors.verticalCenter: parent.verticalCenter
                    width: 44; height: 25
                    radius: Tokens.square ? 0 : 3
                    color: "#1F2937"
                    clip: true
                    Image {
                        anchors.fill: parent
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                        source: panel.player.isWeb || !panel.player.hasVideo ? "" : VideoApp.thumbUrl(panel.player.path, ch.modelData.time + 2, 96)
                    }
                }
                Text {
                    x: 58; anchors.verticalCenter: parent.verticalCenter
                    width: 44
                    text: VideoApp.clock(ch.modelData.time)
                    color: Tokens.sideMuted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                    font.features: { "tnum": 1 }
                }
                Text {
                    x: 106; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 6
                    elide: Text.ElideRight
                    text: ch.modelData.title
                    color: Tokens.sideText
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: ch.current ? Font.DemiBold : Font.Normal
                }
                Accessible.role: Accessible.Button; Accessible.name: qsTr("Chapter %1").arg(ch.modelData.title)
                MouseArea { id: cmouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: panel.player.seekTo(ch.modelData.time) }
            }
        }
    }
}
