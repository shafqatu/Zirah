import QtQuick
import Zirah.Ui
import Zirah.Audio

// The album artists, each with the cover of their latest album in a circle.
Item {
    id: artistsView
    property real bottomRoom: 96
    signal artistClicked(real artistId, string name)

    ArtistsModel { id: artists }

    Row {
        x: 20; y: 16
        spacing: 8
        Text { text: qsTr("Artists"); color: Tokens.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold }
        Text { y: 8; text: Number(artists.count).toLocaleString(Qt.locale(), "f", 0); color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(14) }
    }
    GridView {
        id: view
        x: 20; y: 58
        width: parent.width - 28; height: parent.height - y
        clip: true
        model: artists
        readonly property int columns: Math.max(2, Math.floor((width - 4) / 140))
        cellWidth: Math.floor((width - 4) / columns)
        cellHeight: cellWidth - 20 + 50
        boundsBehavior: Flickable.StopAtBounds
        footer: Item { width: 1; height: artistsView.bottomRoom }
        delegate: Item {
            id: cell
            required property real artistId
            required property string name
            required property int albums
            required property int songs
            required property string artUrl
            width: view.cellWidth; height: view.cellHeight
            Cover {
                id: art
                x: 6
                width: cell.width - 32; height: width
                radius: Tokens.square ? 0 : width / 2
                source: cell.artUrl
            }
            Text {
                anchors.top: art.bottom; anchors.topMargin: 6
                x: art.x; width: art.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                text: cell.name
                color: Tokens.ink
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            }
            Text {
                anchors.top: art.bottom; anchors.topMargin: 24
                x: art.x; width: art.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
                text: cell.albums > 0 ? (cell.albums === 1 ? qsTr("1 album") : qsTr("%1 albums").arg(cell.albums)) : (cell.songs === 1 ? qsTr("1 song") : qsTr("%1 songs").arg(cell.songs))
                color: Tokens.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Artist %1").arg(cell.name)
            Accessible.onPressAction: artistsView.artistClicked(cell.artistId, cell.name)
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: artistsView.artistClicked(cell.artistId, cell.name)
                onDoubleClicked: AudioApp.playArtist(cell.artistId, false)
            }
        }
    }
    ScrollBar { flickable: view; anchors.right: parent.right; anchors.top: view.top; anchors.bottom: view.bottom; anchors.bottomMargin: artistsView.bottomRoom - 10 }
}
