import QtQuick
import Zirah.Ui
import Zirah.Audio
import "AudioIcons.js" as Icons

// An album: its cover, title, artist, year, genre, length, its sound (and
// its loudness when measured), Play, Shuffle and more, and the songs in disc
// and track order, the one playing lit.
Item {
    id: page
    property real albumId: 0
    property real bottomRoom: 96
    signal artistClicked(real artistId, string name)
    signal songMenu(var paths, int index, Item from, real x, real y)
    signal moreClicked(Item from)
    readonly property var info: albumId > 0 && AudioApp.library.revision >= 0 ? AudioApp.library.albumInfo(albumId) : ({})
    readonly property string playingPath: AudioApp.queue.currentPath

    SongsModel { id: songs; source: "album"; key: page.albumId }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: body.height + page.bottomRoom
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Item {
            id: body
            width: flick.width
            height: list.y + list.height
            Cover {
                id: art
                x: 20; y: 18
                width: 170; height: 170
                source: page.info.artUrlLarge || ""
            }
            Column {
                x: art.x + art.width + 18; y: art.y + 8
                width: parent.width - x - 20
                spacing: 4
                Text { text: qsTr("ALBUM"); color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.6 }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: page.info.title || ""
                    color: Tokens.ink
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(28); font.weight: Font.Bold
                }
                Text {
                    text: page.info.artist || ""
                    color: Tokens.link
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Link
                    Accessible.name: qsTr("Artist %1").arg(page.info.artist || "")
                    Accessible.onPressAction: page.artistClicked(page.info.artistId, page.info.artist)
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.artistClicked(page.info.artistId, page.info.artist) }
                }
                Text {
                    text: [page.info.year > 0 ? page.info.year : "", page.info.genre || "", ((page.info.songs || 0) === 1 ? qsTr("1 song") : qsTr("%1 songs").arg(page.info.songs || 0)),
                           qsTr("%1 min").arg(Math.round((page.info.length || 0) / 60))].filter((s) => s !== "").join(" · ")
                    color: Tokens.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Flow {
                    width: parent.width
                    spacing: 6
                    topPadding: 2
                    TagLabel { visible: (page.info.quality || "") !== ""; text: page.info.quality || "" }
                    TagLabel {
                        visible: page.info.albumGain !== undefined
                        text: qsTr("Album loudness %1 dB").arg(page.info.albumGain !== undefined ? Number(page.info.albumGain).toFixed(1).replace("-", "−") : "")
                    }
                }
                Row {
                    spacing: 8
                    topPadding: 8
                    PageButton { primary: true; icon: Icons.play; text: qsTr("Play"); onClicked: AudioApp.playAlbum(page.albumId, 0, false) }
                    PageButton { icon: Icons.shuffle; text: qsTr("Shuffle"); onClicked: AudioApp.playAlbum(page.albumId, 0, true) }
                    PageButton { id: more; icon: Icons.more; tip: qsTr("More"); onClicked: page.moreClicked(more) }
                }
            }

            // The songs
            Item {
                id: header
                x: 20; y: art.y + art.height + 16
                width: parent.width - 40; height: 26
                Text { x: 4; anchors.verticalCenter: parent.verticalCenter; text: "#"; color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
                Text { x: 40; anchors.verticalCenter: parent.verticalCenter; text: qsTr("TITLE"); color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.5 }
                Text { anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter; text: qsTr("TIME"); color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.5 }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Tokens.line }
            }
            Column {
                id: list
                x: 20; y: header.y + header.height + 2
                width: parent.width - 40
                Repeater {
                    model: songs
                    delegate: Rectangle {
                        id: row
                        required property int index
                        required property string path
                        required property string title
                        required property int track
                        required property string lengthText
                        required property bool loved
                        readonly property bool current: path === page.playingPath
                        width: list.width; height: 32
                        radius: Tokens.square ? 0 : 6
                        color: current ? Tokens.rowOn : (mouse.containsMouse ? Tokens.rowHover : "transparent")
                        Text {
                            visible: !row.current
                            x: 4; width: 24; horizontalAlignment: Text.AlignRight
                            anchors.verticalCenter: parent.verticalCenter
                            text: row.track > 0 ? row.track : row.index + 1
                            color: Tokens.muted
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.features: { "tnum": 1 }
                        }
                        PathIcon { visible: row.current; x: 12; anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.2; path: Icons.bars; color: Tokens.rowOnInk }
                        Text {
                            x: 40; width: parent.width - 130; elide: Text.ElideRight
                            anchors.verticalCenter: parent.verticalCenter
                            text: row.title
                            color: row.current ? Tokens.rowOnInk : Tokens.ink
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: row.current ? Font.DemiBold : Font.Medium
                        }
                        Text {
                            visible: row.loved
                            anchors.right: time.left; anchors.rightMargin: 20; anchors.verticalCenter: parent.verticalCenter
                            text: "\u2665"; color: Tokens.heart; font.pixelSize: Theme.fs(14)
                        }
                        Text {
                            id: time
                            anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter
                            text: row.lengthText
                            color: row.current ? Tokens.rowOnInk : Tokens.ink
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: row.current ? Font.DemiBold : Font.Normal; font.features: { "tnum": 1 }
                        }
                        Accessible.role: Accessible.ListItem
                        Accessible.name: qsTr("%1, %2").arg(row.title).arg(row.lengthText)
                        Accessible.onPressAction: AudioApp.playAlbum(page.albumId, row.index, false)
                        MouseArea {
                            id: mouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onClicked: (e) => { if (e.button === Qt.RightButton) page.songMenu(songs.paths(), row.index, row, e.x, e.y) }
                            onDoubleClicked: AudioApp.playAlbum(page.albumId, row.index, false)
                        }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.bottomMargin: page.bottomRoom - 10 }
}
