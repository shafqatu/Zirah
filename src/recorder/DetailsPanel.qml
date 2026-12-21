import QtQuick
import Zirah.Ui
import Zirah.Recorder
import "RecorderIcons.js" as Icons

// Details & share: the title (which is the file's name), who, the album and
// a note, the markers (named, and a click away), what kind of file it is,
// and passing it on: Nearby Share, Show in Files, Open in Zirah Audio.
SidePanel {
    id: panel
    required property var editor
    title: qsTr("Details")
    footerHeight: 140
    readonly property var c: Theme.c

    Repeater {
        model: [{ key: "title", label: qsTr("Title") }, { key: "artist", label: qsTr("By") }, { key: "album", label: qsTr("Album") }, { key: "comment", label: qsTr("Note") }]
        Item {
            id: fieldRow
            required property var modelData
            width: parent.width; height: 30
            Text { anchors.verticalCenter: parent.verticalCenter; text: modelData.label; color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            Field {
                id: field
                x: 52; width: parent.width - 52; height: 28
                name: fieldRow.modelData.label
                readonly property string saved: fieldRow.modelData.key === "title" ? panel.editor.name : (panel.editor.tags[fieldRow.modelData.key] || "")
                text: saved
                // Saved when the field is left (or Enter): the title renames the file
                Connections {
                    target: field.input
                    function onEditingFinished() { if (field.text !== field.saved) panel.editor.setTag(fieldRow.modelData.key, field.text) }
                }
            }
        }
    }

    Text { topPadding: 6; text: qsTr("Markers"); color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
    Text {
        visible: panel.editor.markers.length === 0
        width: parent.width; wrapMode: Text.WordWrap
        text: qsTr("None yet. Press M while it plays to mark a moment.")
        color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
    }
    Repeater {
        model: panel.editor.markers
        Item {
            id: mark
            required property var modelData
            required property int index
            width: parent.width; height: 28
            Rectangle {
                width: 18; height: 18; anchors.verticalCenter: parent.verticalCenter
                radius: Tokens.square ? 0 : 4
                color: Tokens.flag
                Text { anchors.centerIn: parent; text: mark.index + 1; color: Tokens.flagInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold }
            }
            Text {
                x: 26; anchors.verticalCenter: parent.verticalCenter
                width: 42
                text: RecorderApp.minutes(mark.modelData.time)
                color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: Player.seek(mark.modelData.time) }
            }
            TextInput {
                id: markName
                x: 72; width: parent.width - 72 - 24
                anchors.verticalCenter: parent.verticalCenter
                text: mark.modelData.name
                color: Tokens.sideText
                selectionColor: panel.c.accent
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                clip: true
                onEditingFinished: if (text.trim() !== "" && text !== mark.modelData.name) panel.editor.renameMarker(mark.index, text)
            }
            IconButton {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                size: 22; iconSize: 12; icon: Icons.close; tip: qsTr("Remove this marker")
                ink: Tokens.sideMuted; hoverBg: Theme.t.sideHover
                opacity: hover.hovered ? 1 : 0
                onClicked: panel.editor.removeMarker(mark.index)
            }
            HoverHandler { id: hover }
        }
    }

    // What it is
    Rectangle {
        width: parent.width
        height: facts.implicitHeight + 18
        radius: Tokens.r
        color: Tokens.sideCard
        border.width: 1; border.color: Tokens.sideCardBorder
        Column {
            id: facts
            x: 10; y: 9; width: parent.width - 20
            spacing: 3
            Repeater {
                model: [[qsTr("Kind"), panel.editor.kindText], [qsTr("Length", "time"), RecorderApp.minutes(panel.editor.duration)],
                        [qsTr("Size"), panel.editor.sizeText], [qsTr("Where"), panel.editor.where]]
                Row {
                    required property var modelData
                    spacing: 8
                    Text { width: 58; text: modelData[0]; color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                    Text { text: modelData[1]; color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                }
            }
        }
    }

    footer: Column {
        width: parent.width
        anchors.bottom: parent.bottom
        spacing: 8
        ShareButton { text: qsTr("Nearby Share"); icon: Icons.share; primary: true; onClicked: panel.editor.share() }
        ShareButton { text: qsTr("Show in Files"); icon: Icons.folder; onClicked: panel.editor.showInFiles() }
        ShareButton { text: qsTr("Open in Zirah Audio"); icon: Icons.note; onClicked: panel.editor.openInAudio() }
    }

    // A full-width button with an icon, in the theme's button looks
    component ShareButton: Rectangle {
        id: sb
        property string text: ""
        property string icon: ""
        property bool primary: false
        signal clicked()
        readonly property var t: Theme.t
        width: parent ? parent.width : 200; height: 30
        radius: t.pRadius
        gradient: Gradient {
            GradientStop { position: 0; color: sb.primary ? sb.t.pBg : sb.t.sBg }
            GradientStop { position: 1; color: sb.primary ? sb.t.pBg2 : sb.t.sBg2 }
        }
        border.width: 1; border.color: sb.primary ? (sb.t.pBorder === "transparent" ? sb.t.pBg : sb.t.pBorder) : sb.t.sBorder
        Rectangle { anchors.fill: parent; radius: parent.radius; color: sbMouse.pressed ? Qt.rgba(0, 0, 0, 0.12) : (sbMouse.containsMouse ? Qt.rgba(1, 1, 1, 0.12) : "transparent") }
        Row {
            anchors.centerIn: parent
            spacing: 7
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.1; path: sb.icon; color: sb.primary ? sb.t.pText : sb.t.sText }
            Text { anchors.verticalCenter: parent.verticalCenter; text: sb.text; color: sb.primary ? sb.t.pText : sb.t.sText; font.family: sb.t.font; font.pixelSize: Theme.fs(12.5); font.weight: sb.primary ? Font.DemiBold : Font.Medium }
        }
        MouseArea { id: sbMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sb.clicked() }
        Accessible.role: Accessible.Button
        Accessible.name: text
    }
}
