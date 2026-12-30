import QtQuick
import Zirah.Ui
import Zirah.Video
import "VideoIcons.js" as Icons

// Nothing playing yet: open something, or carry on with what was watched lately.
Item {
    id: empty
    signal openClicked()
    signal addressClicked()
    readonly property var recent: VideoApp.recent

    Column {
        anchors.centerIn: parent
        anchors.verticalCenterOffset: recentRow.visible ? -60 : 0
        spacing: 14
        PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 54; lineWidth: 1.4; path: Icons.film; color: Qt.rgba(1, 1, 1, 0.55) }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Open a video or some music")
            color: "#FFFFFF"
            font.family: Theme.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.Bold
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("or drop one here. Every common kind plays.")
            color: Qt.rgba(1, 1, 1, 0.65)
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 10
            Rectangle {
                width: openText.implicitWidth + 30; height: 34
                radius: Tokens.square ? 0 : 8
                color: Tokens.mono ? "#FFFFFF" : "#FFFFFF"
                Text { id: openText; anchors.centerIn: parent; text: qsTr("Open…"); color: "#0B0F19"; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Accessible.role: Accessible.Button; Accessible.name: qsTr("Open…")
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: empty.openClicked() }
            }
            Rectangle {
                width: addrRow.implicitWidth + 30; height: 34
                radius: Tokens.square ? 0 : 8
                color: "transparent"; border.width: 1; border.color: Qt.rgba(1, 1, 1, 0.35)
                Row {
                    id: addrRow
                    anchors.centerIn: parent; spacing: 6
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; path: Icons.globe; color: "#FFFFFF" }
                    Text { text: qsTr("Open a web address…"); color: "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(13) }
                }
                Accessible.role: Accessible.Button; Accessible.name: qsTr("Open a web address…")
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: empty.addressClicked() }
            }
        }
    }
    Column {
        id: recentRow
        // (not in a low window, where it would sit on the buttons above)
        visible: empty.recent.length > 0 && empty.height >= 450
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom; anchors.bottomMargin: 30
        spacing: 10
        Text { text: qsTr("Carry on watching"); color: Qt.rgba(1, 1, 1, 0.7); font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
        Row {
            spacing: 12
            Repeater {
                model: empty.recent.slice(0, Math.max(1, Math.floor((empty.width - 40) / 172)))
                delegate: Column {
                    id: rec
                    required property var modelData
                    width: 160; spacing: 5
                    Rectangle {
                        width: 160; height: 90
                        radius: Tokens.square ? 0 : 6
                        color: "#1A1A1E"
                        clip: true
                        Image {
                            anchors.fill: parent
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                            source: VideoApp.thumbUrl(rec.modelData.path, rec.modelData.position, 192)
                        }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 3; color: Qt.rgba(0, 0, 0, 0.5) }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width * rec.modelData.watched; height: 3; color: Tokens.mono ? "#FFFFFF" : "#EF4444" }
                        Accessible.role: Accessible.Button; Accessible.name: qsTr("Play %1").arg(rec.modelData.name)
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: VideoApp.open(rec.modelData.path) }
                    }
                    Text { width: 160; elide: Text.ElideRight; text: rec.modelData.name; color: "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
        }
    }
}
