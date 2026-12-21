import QtQuick
import Zirah.Ui
import Zirah.Audio

// What a search found: artists, albums, then songs (FTS5 over title, artist,
// album and genre; each word a beginning, as you type).
Item {
    id: results
    property string text: ""
    property real bottomRoom: 96
    signal albumClicked(real albumId)
    signal artistClicked(real artistId, string name)
    signal songMenu(var paths, int index, Item from, real x, real y)
    readonly property var quick: text.trim() !== "" && AudioApp.library.revision >= 0 ? AudioApp.library.search(text, 12) : ({})

    Column {
        id: top
        x: 20; y: 16
        width: parent.width - 40
        spacing: 10
        Text {
            width: parent.width; elide: Text.ElideRight
            text: qsTr("Results for “%1”").arg(results.text)
            color: Tokens.ink
            font.family: Theme.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold
        }
        Flow {
            visible: (results.quick.artists || []).length > 0
            width: parent.width
            spacing: 6
            Repeater {
                model: results.quick.artists || []
                ChoiceChip {
                    required property var modelData
                    text: modelData.name
                    onClicked: results.artistClicked(modelData.artistId, modelData.name)
                }
            }
        }
        ListView {
            visible: (results.quick.albums || []).length > 0
            width: parent.width; height: 140
            orientation: ListView.Horizontal
            spacing: 12
            clip: true
            model: results.quick.albums || []
            delegate: Item {
                required property var modelData
                width: 100; height: 140
                Cover { width: 100; height: 100; source: modelData.artUrl }
                Text { y: 104; width: 100; elide: Text.ElideRight; text: modelData.title; color: Tokens.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Text { y: 120; width: 100; elide: Text.ElideRight; text: modelData.artist; color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                Accessible.role: Accessible.Button; Accessible.name: qsTr("Album %1 by %2").arg(modelData.title).arg(modelData.artist)
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: results.albumClicked(modelData.albumId) }
            }
        }
    }
    SongTable {
        y: top.y + top.height - 6
        width: parent.width
        height: parent.height - y
        source: "search"
        key: results.text
        heading: qsTr("Songs")
        from: results.text
        sortable: false
        bottomRoom: results.bottomRoom
        onSongMenu: (paths, index, from, x, y) => results.songMenu(paths, index, from, x, y)
    }
}
