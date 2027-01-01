import QtQuick
import Zirah.Ui
import Zirah.Video
import "VideoIcons.js" as Icons

// Playing from the web: a link straight to a video or a stream (HLS, DASH,
// RTSP). Zirah Video doesn't fetch web pages or sign in anywhere.
Item {
    id: sheet
    signal closed()
    signal play(string address)
    readonly property var c: Theme.c
    readonly property var t: Theme.t
    function open() { field.text = ""; visible = true; field.forceActiveFocus() }
    Rectangle { anchors.fill: parent; color: sheet.t.ovBg; MouseArea { anchors.fill: parent; onClicked: sheet.closed() } }
    Rectangle {
        anchors.centerIn: parent
        width: Math.min(parent.width - 40, 520); height: col.implicitHeight + 36
        radius: sheet.c.radius
        color: Qt.color(sheet.t.cBg).a < 0.95 ? sheet.t.cSolid : sheet.t.cBg
        border.width: 1; border.color: sheet.t.popBorder
        MouseArea { anchors.fill: parent }
        Column {
            id: col
            x: 18; y: 18; width: parent.width - 36
            spacing: 12
            Row {
                spacing: 8
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 2; path: Icons.globe; color: sheet.c.accent }
                Text { text: qsTr("Play from a web address"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.Bold }
            }
            Rectangle {
                width: parent.width; height: 34
                radius: sheet.c.fieldRadius
                color: sheet.c.fieldBg; border.width: 1; border.color: field.activeFocus ? sheet.c.accent : sheet.c.fieldBorder
                TextInput {
                    id: field
                    x: 10; width: parent.width - 20; anchors.verticalCenter: parent.verticalCenter
                    clip: true
                    color: sheet.c.fieldText
                    font.family: sheet.t.font; font.pixelSize: Theme.fs(13)
                    selectByMouse: true
                    onAccepted: if (text.trim() !== "") sheet.play(text.trim())
                    Keys.onEscapePressed: sheet.closed()
                    Text {
                        visible: field.text === ""
                        width: parent.width; elide: Text.ElideRight   // (a hint that doesn't fit is cut short inside its box)
                        text: "https://example.com/film.mp4"
                        color: sheet.c.muted
                        font: field.font
                    }
                }
            }
            Text {
                width: parent.width; wrapMode: Text.WordWrap
                text: qsTr("A link straight to a video, or a stream (HLS, DASH, RTSP). The player connects to that address only; OpenSnitch asks the first time it goes online.")
                color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                PushButton { text: qsTr("Cancel"); onClicked: sheet.closed() }
                PushButton { primary: true; text: qsTr("Play"); enabled: field.text.trim() !== ""; onClicked: sheet.play(field.text.trim()) }
            }
        }
    }
}
