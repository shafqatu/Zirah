import QtQuick
import Zirah.Ui
import Zirah.Audio
import "AudioIcons.js" as Icons

// A list of songs with their covers, artists, albums and lengths: all songs,
// recently added, loved, recordings, a playlist, or what a search found.
// Sorted by the chips at the top; double-click plays from that song.
Item {
    id: table
    property string source: "songs"
    property var key: undefined
    property string heading: ""
    property string from: heading              // the queue's "from …"
    property bool sortable: true
    property bool showPlayButtons: true
    property real bottomRoom: 96
    property alias model: songs
    signal songMenu(var paths, int index, Item from, real x, real y)
    readonly property string playingPath: AudioApp.queue.currentPath

    SongsModel {
        id: songs
        source: table.source
        key: table.key
        sort: table.sortable ? (AudioApp.settings["sort_" + table.source] || "") : ""
        descending: table.sortable && AudioApp.settings["desc_" + table.source] === true
    }

    // The heading and its count, cut short before Play and Shuffle in a narrow window
    // (their full widths measured apart: an elided Text's implicitWidth can follow its width)
    readonly property real headRoom: width - 40 - (playButtons.visible ? playButtons.width + 16 : 0)
    TextMetrics { id: headingWords; text: table.heading; font: headingText.font }
    TextMetrics { id: totalWords; text: songs.totalText; font: totalText.font }
    Row {
        id: head
        x: 20; y: 16
        spacing: 8
        Text {
            id: headingText
            width: Math.max(0, Math.min(Math.ceil(headingWords.advanceWidth) + 1, table.headRoom - Math.min(Math.ceil(totalWords.advanceWidth) + 9, table.headRoom * 0.4)))
            elide: Text.ElideRight
            text: table.heading
            color: Tokens.ink
            font.family: Theme.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold
        }
        Text {
            id: totalText
            y: 8
            width: Math.max(0, Math.min(Math.ceil(totalWords.advanceWidth) + 1, table.headRoom - headingText.width - 8))
            elide: Text.ElideRight
            text: songs.totalText
            color: Tokens.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
        }
    }
    Row {
        id: playButtons
        anchors.right: parent.right; anchors.rightMargin: 20
        y: 14
        spacing: 8
        visible: table.showPlayButtons && songs.count > 0
        PageButton { primary: true; icon: Icons.play; text: qsTr("Play"); onClicked: AudioApp.play(songs.paths(), 0, table.from) }
        PageButton { icon: Icons.shuffle; text: qsTr("Shuffle"); onClicked: AudioApp.shufflePlay(songs.paths(), table.from) }
    }
    // The sorts, while all of them fit (measured apart: a hidden row lays out nothing)
    readonly property var sortChoices: [{ id: "", label: qsTr("As listed") }, { id: "name", label: qsTr("Name") }, { id: "artist", label: qsTr("Artist") },
                    { id: "album", label: qsTr("Album") }, { id: "year", label: qsTr("Year") }, { id: "added", label: qsTr("Date added") },
                    { id: "plays", label: qsTr("Plays") }, { id: "length", label: qsTr("Length", "time") }]
    FontMetrics { id: chipMetrics; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
    readonly property real sortsWidth: {
        chipMetrics.font   // (follows the text size)
        let w = 0
        for (const m of sortChoices) w += Math.ceil(chipMetrics.advanceWidth(m.label + " ↓")) + 20 + 6
        return w
    }
    Row {
        id: sorts
        visible: table.sortable && table.width >= table.sortsWidth + 40
        x: 20; y: 52
        spacing: 6
        Repeater {
            model: table.sortChoices
            ChoiceChip {
                required property var modelData
                text: modelData.label + (songs.sort === modelData.id && modelData.id !== "" ? (songs.descending ? " ↓" : " ↑") : "")
                on: songs.sort === modelData.id
                onClicked: {
                    if (songs.sort === modelData.id && modelData.id !== "") AudioApp.set("desc_" + table.source, !songs.descending)
                    else { AudioApp.set("sort_" + table.source, modelData.id); AudioApp.set("desc_" + table.source, false) }
                }
            }
        }
    }

    ListView {
        id: view
        x: 20
        y: sorts.visible ? 86 : 58
        width: parent.width - 40
        height: parent.height - y
        clip: true
        model: songs
        boundsBehavior: Flickable.StopAtBounds
        footer: Item { width: 1; height: table.bottomRoom }
        delegate: Rectangle {
            id: row
            required property int index
            required property string path
            required property string title
            required property string artist
            required property string album
            required property string lengthText
            required property string artUrl
            required property bool loved
            readonly property bool current: path === table.playingPath
            width: view.width; height: 44
            radius: Tokens.square ? 0 : 6
            color: current ? Tokens.rowOn : (mouse.containsMouse ? Tokens.rowHover : "transparent")
            Cover { x: 6; anchors.verticalCenter: parent.verticalCenter; width: 34; height: 34; radius: Tokens.square ? 0 : 4; source: row.artUrl; playing: false }
            Column {
                x: 52; anchors.verticalCenter: parent.verticalCenter
                width: (parent.width - 52 - 70) * 0.55
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: row.title
                    color: row.current ? Tokens.rowOnInk : Tokens.ink
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: row.current ? Font.DemiBold : Font.Medium
                }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: row.artist
                    color: Tokens.muted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Text {
                x: 52 + (parent.width - 52 - 70) * 0.58
                width: (parent.width - 52 - 70) * 0.42 - 10; elide: Text.ElideRight
                anchors.verticalCenter: parent.verticalCenter
                text: row.album
                color: Tokens.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Text {
                visible: row.loved
                anchors.right: time.left; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                text: "\u2665"; color: Tokens.heart; font.pixelSize: Theme.fs(14)
            }
            Text {
                id: time
                anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                text: row.lengthText
                color: row.current ? Tokens.rowOnInk : Tokens.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.features: { "tnum": 1 }
            }
            Accessible.role: Accessible.ListItem
            Accessible.name: qsTr("%1 by %2, %3").arg(row.title).arg(row.artist).arg(row.lengthText)
            Accessible.onPressAction: AudioApp.play(songs.paths(), row.index, table.from)
            MouseArea {
                id: mouse
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: (e) => { if (e.button === Qt.RightButton) table.songMenu(songs.paths(), row.index, row, e.x, e.y) }
                onDoubleClicked: AudioApp.play(songs.paths(), row.index, table.from)
            }
        }
    }
    ScrollBar { flickable: view; anchors.right: parent.right; anchors.top: view.top; anchors.bottom: view.bottom; anchors.bottomMargin: table.bottomRoom - 10 }

    Text {
        visible: songs.count === 0
        anchors.centerIn: parent
        width: Math.min(parent.width - 60, 380)
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        text: table.source === "loved" ? qsTr("Songs you love show up here. Right-click a song and choose Love.")
            : table.source === "recordings" ? qsTr("Recordings from Zirah Recorder show up here.")
            : table.source === "search" ? qsTr("Nothing found.")
            : table.source === "playlist" ? qsTr("This playlist is empty. Right-click songs and choose Add to playlist.")
            : table.source === "recent" ? qsTr("Nothing added in the last 30 days.")
            : qsTr("No songs yet.")
        color: Tokens.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(14)
    }
}
