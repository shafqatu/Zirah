import QtQuick
import Zirah.Ui
import Zirah.Audio
import "AudioIcons.js" as Icons

// Albums as a grid of covers, with Hi-Res, Lossless and DSD on the ones that
// are; sorted by name, artist, year, when added or how often played. With an
// artist, that artist's albums (and a Play button for all their songs).
Item {
    id: grid
    property real artistId: 0
    property string artistName: ""
    property real bottomRoom: 96               // the playing bar floats over the last row
    signal albumClicked(real albumId)
    signal albumMenu(real albumId, Item from, real x, real y)
    readonly property real playingAlbum: AudioApp.nowPlaying.albumId || 0

    AlbumsModel {
        id: albums
        artistId: grid.artistId
        sort: grid.artistId > 0 ? "year" : (AudioApp.settings.albumSort || "name")
    }

    // The heading's full width, the sorts' and Play and Shuffle's, measured apart
    // (an elided Text's implicitWidth can follow its width; a hidden row lays out nothing)
    TextMetrics { id: titleWords; text: title.text; font: title.font }
    readonly property var sortChoices: [{ id: "name", label: qsTr("Albums") }, { id: "artist", label: qsTr("Artist") }, { id: "year", label: qsTr("Year") },
                    { id: "added", label: qsTr("Recently added") }, { id: "plays", label: qsTr("Most played") }]
    FontMetrics { id: chipMetrics; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
    readonly property real sortsWidth: {
        chipMetrics.font   // (follows the text size)
        let w = 0
        for (const m of sortChoices) w += Math.ceil(chipMetrics.advanceWidth(m.label)) + 20 + 6
        return w
    }
    // What's at the right of the heading: the sorts while they fit beside it, or an artist's Play and Shuffle
    readonly property real endWidth: grid.artistId > 0 ? artistButtons.width : sortRow.visible ? sortsWidth : 0
    Row {
        id: head
        x: 20; y: 16
        width: parent.width - 40
        spacing: 8
        Text {
            id: title
            width: Math.max(0, Math.min(Math.ceil(titleWords.advanceWidth) + 1, grid.width - 40 - (grid.endWidth > 0 ? grid.endWidth + 16 : 0) - 50))
            elide: Text.ElideRight
            text: grid.artistId > 0 ? grid.artistName : qsTr("Albums")
            color: Tokens.ink
            font.family: Theme.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold
        }
        Text {
            text: Number(albums.count).toLocaleString(Qt.locale(), "f", 0)
            color: Tokens.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(14)
            y: 8
        }
    }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 20
        y: 16
        id: sortRow
        spacing: 6
        visible: grid.artistId === 0 && grid.width >= Math.ceil(titleWords.advanceWidth) + 50 + grid.sortsWidth + 56
        Repeater {
            model: grid.sortChoices
            ChoiceChip {
                required property var modelData
                text: modelData.label
                on: albums.sort === modelData.id
                onClicked: AudioApp.set("albumSort", modelData.id)
            }
        }
    }
    Row {
        id: artistButtons
        anchors.right: parent.right; anchors.rightMargin: 20
        y: 14
        spacing: 8
        visible: grid.artistId > 0
        PageButton { primary: true; icon: Icons.play; text: qsTr("Play"); onClicked: AudioApp.playArtist(grid.artistId, false) }
        PageButton { icon: Icons.shuffle; text: qsTr("Shuffle"); onClicked: AudioApp.playArtist(grid.artistId, true) }
    }

    GridView {
        id: view
        x: 20; y: 58
        width: parent.width - 28
        height: parent.height - y
        clip: true
        model: albums
        readonly property int columns: Math.max(2, Math.floor((width - 4) / 158))
        cellWidth: Math.floor((width - 4) / columns)
        cellHeight: cellWidth - 12 + 52
        boundsBehavior: Flickable.StopAtBounds
        footer: Item { width: 1; height: grid.bottomRoom }
        delegate: Item {
            id: cell
            required property real albumId
            required property string title
            required property string artist
            required property string artUrl
            required property string badge
            width: view.cellWidth; height: view.cellHeight
            Cover {
                id: art
                width: cell.width - 12; height: width
                source: cell.artUrl
                badge: cell.badge
                playing: cell.albumId === grid.playingAlbum
            }
            Text {
                anchors.top: art.bottom; anchors.topMargin: 6
                width: art.width; elide: Text.ElideRight
                text: cell.title
                color: Tokens.ink
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            }
            Text {
                anchors.top: art.bottom; anchors.topMargin: 24
                width: art.width; elide: Text.ElideRight
                text: cell.artist
                color: Tokens.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Album %1 by %2").arg(cell.title).arg(cell.artist)
            Accessible.onPressAction: grid.albumClicked(cell.albumId)
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                cursorShape: Qt.PointingHandCursor
                onClicked: (e) => {
                    if (e.button === Qt.RightButton) grid.albumMenu(cell.albumId, cell, e.x, e.y)
                    else grid.albumClicked(cell.albumId)
                }
                onDoubleClicked: AudioApp.playAlbum(cell.albumId, 0, false)
            }
        }
    }
    ScrollBar { flickable: view; anchors.right: parent.right; anchors.top: view.top; anchors.bottom: view.bottom; anchors.bottomMargin: grid.bottomRoom - 10 }

    Text {
        visible: albums.count === 0 && grid.artistId === 0
        anchors.centerIn: parent
        width: Math.min(parent.width - 60, 380)
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        text: AudioApp.library.scanning ? qsTr("Reading your music…")
                                         : qsTr("No albums yet. Songs put in your Music folder show up here by themselves.")
        color: Tokens.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(14)
    }
}
