import QtQuick
import Zirah.Ui
import Zirah.Files

// What Files' own search couldn't find by its letters: the files in this
// folder that mean the same as what was typed, closest first (src/meaning,
// through Zirah's search; on this computer only). Apart from the folder's
// own results, and only while search by meaning is on (Control Panel ›
// Search). Pressing one shows it in its folder.
Item {
    id: strip
    required property var host
    readonly property var folder: host.folderModel
    readonly property string words: folder.filter || ""
    readonly property bool wanted: Meaning.on && words.trim().length >= 3 && folder.path.startsWith("/")
    readonly property var files: (Meaning.answer.files || []).concat(Meaning.answer.photos || []).sort((a, b) => b.close - a.close)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: host.mono
    readonly property color violet: mono ? t.cText : t.dark ? "#B793F5" : "#5B30B2"
    visible: wanted && files.length > 0
    height: visible ? 112 : 0
    onWantedChanged: refresh()
    onWordsChanged: refresh()
    function refresh() { if (wanted) Meaning.ask(words, { folder: folder.path, limit: 12 }); else Meaning.forget() }

    Rectangle { width: parent.width; height: 1; color: strip.host.divider }
    Row {
        x: 16; y: 9
        spacing: 7
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; color: strip.violet; path: "M4 5h16v11H11l-4 4v-4H4z M8 9h8 M8 12h5" }
        Text { text: qsTr("By meaning"); color: strip.violet; font.family: strip.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
        Text { text: qsTr("close to “%1”, in this folder").arg(strip.words.trim()); color: strip.c.muted; font.family: strip.t.font; font.pixelSize: Theme.fs(12); width: Math.min(implicitWidth, strip.width - 190); elide: Text.ElideRight }
    }
    ListView {
        x: 14; y: 32
        width: parent.width - 28; height: 72
        orientation: ListView.Horizontal
        spacing: 8
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: strip.files
        delegate: Rectangle {
            id: card
            required property var modelData
            width: 232; height: 70
            radius: strip.host.square ? 0 : 9
            color: cardMouse.containsMouse ? strip.host.hoverFill : "transparent"
            border.width: 1; border.color: strip.mono ? strip.t.cText : strip.c.cardBorder
            RoundPicture { id: thumb; visible: card.modelData.picture === true; x: 8; y: 8; width: 62; height: 54; source: visible ? card.modelData.thumb || "" : ""; radius: strip.host.square ? 0 : 6; edge: strip.mono ? strip.t.cText : strip.host.alpha(strip.c.text, 0.12) }
            ItemIcon { visible: !thumb.visible; x: 10; y: 14; width: 48; height: 42; kind: "doc"; path: card.modelData.path }
            Column {
                x: thumb.visible ? 80 : 68; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - 10
                spacing: 2
                Text { width: parent.width; elide: Text.ElideMiddle; text: card.modelData.name; color: strip.c.text; font.family: strip.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                    text: card.modelData.picture ? card.modelData.where || "" : (card.modelData.snippet || "").replace(/[\u0001\u0002]/g, "")
                    textFormat: Text.PlainText
                    color: strip.c.muted; font.family: strip.t.font; font.pixelSize: Theme.fs(11)
                }
            }
            MouseArea {
                id: cardMouse
                anchors.fill: parent; hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: strip.host.showInFolder(card.modelData.path)
                Accessible.role: Accessible.Button
                Accessible.name: card.modelData.name
            }
        }
    }
}
