import QtQuick
import Zirah.Ui
import Zirah.Audio
import "AudioIcons.js" as Icons

// The sidebar: search, the library's lists with their counts, the
// playlists (~/Music/Playlists) and, at the foot, how big the library is and
// whether it's being read.
Item {
    id: side
    property string view: "albums"
    property string playlist: ""
    property alias searchText: searchInput.text
    signal chosen(string view)
    signal playlistChosen(string playlist)
    signal playlistMenu(string playlist, string name, Item from)
    signal newPlaylist()
    signal searched(string text)
    readonly property var lib: AudioApp.library
    readonly property string fmt: Qt.locale().name

    function focusSearch() { searchInput.forceActiveFocus() }
    function count(n) { return Number(n).toLocaleString(Qt.locale(), "f", 0) }

    // The search box
    Rectangle {
        id: search
        x: 12; y: 12
        width: parent.width - 24; height: 30
        radius: Tokens.square ? 0 : 7
        color: Theme.t.fieldBg
        border.width: searchInput.activeFocus ? 2 : 1
        border.color: searchInput.activeFocus ? Tokens.sideAccent : Theme.t.fieldBorder
        PathIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.2; path: Icons.search; color: Tokens.sideMuted }
        TextInput {
            id: searchInput
            x: 31; width: parent.width - 40
            anchors.verticalCenter: parent.verticalCenter
            color: Theme.t.fieldText
            selectByMouse: true
            clip: true
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
            onTextEdited: side.searched(text)
            Keys.onEscapePressed: { text = ""; side.searched("") }
            Accessible.name: qsTr("Search music")
        }
        Text {
            visible: searchInput.text === "" && !searchInput.activeFocus
            width: parent.width - 41; elide: Text.ElideRight   // (a hint that doesn't fit is cut short inside its box)
            x: 31; anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Search music")
            color: Tokens.sideMuted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
        }
    }

    component Heading: Text {
        x: 20
        color: Tokens.sideMuted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.6
    }
    component Row_: Rectangle {
        id: r
        property string icon: ""
        property string label: ""
        property string number: ""
        property bool on: false
        property color ink: on ? Tokens.sideAccent : Tokens.sideText
        signal clicked()
        signal menu(Item from)
        x: 10; width: side.width - 20; height: 31
        radius: Tokens.square ? 0 : 7
        color: on ? Tokens.sideAccentSoft : (rowMouse.containsMouse ? Theme.t.sideHover || Tokens.rowHover : "transparent")
        border.width: on && Tokens.mono ? 1 : 0
        border.color: "#000000"
        PathIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 1.9; path: r.icon; color: r.ink }
        Text {
            x: 34; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 34 - countText.width - 14; elide: Text.ElideRight
            text: r.label; color: r.ink
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: r.on ? Font.DemiBold : Font.Medium
        }
        Text {
            id: countText
            anchors.right: parent.right; anchors.rightMargin: 9; anchors.verticalCenter: parent.verticalCenter
            text: r.number; color: r.on ? Tokens.sideAccent : Tokens.sideMuted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: r.on ? Font.DemiBold : Font.Normal
        }
        Accessible.role: Accessible.Button
        Accessible.name: r.number !== "" ? qsTr("%1, %2").arg(r.label).arg(r.number) : r.label
        Accessible.checked: r.on
        Accessible.onPressAction: r.clicked()
        MouseArea {
            id: rowMouse
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            cursorShape: Qt.PointingHandCursor
            onClicked: (e) => { if (e.button === Qt.RightButton) r.menu(r); else r.clicked() }
        }
    }

    Flickable {
        id: flick
        anchors.top: search.bottom; anchors.topMargin: 10
        anchors.bottom: foot.top; anchors.bottomMargin: 6
        width: parent.width
        contentHeight: col.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            width: flick.width
            spacing: 2
            Heading { text: qsTr("LIBRARY"); height: 24 }
            Repeater {
                model: [
                    { view: "albums", icon: Icons.grid, label: qsTr("Albums"), n: side.lib.albumCount },
                    { view: "songs", icon: Icons.note, label: qsTr("Songs"), n: side.lib.songCount },
                    { view: "artists", icon: Icons.person, label: qsTr("Artists"), n: side.lib.artistCount },
                    { view: "recent", icon: Icons.clock, label: qsTr("Recently added"), n: side.lib.recentCount },
                    { view: "loved", icon: Icons.heart, label: qsTr("Loved"), n: side.lib.lovedCount },
                    { view: "recordings", icon: Icons.mic, label: qsTr("Recordings"), n: side.lib.recordingCount }
                ]
                Row_ {
                    required property var modelData
                    icon: modelData.icon; label: modelData.label; number: side.count(modelData.n)
                    on: side.view === modelData.view
                        || (modelData.view === "albums" && side.view === "album")
                        || (modelData.view === "artists" && side.view === "artist")
                    onClicked: side.chosen(modelData.view)
                }
            }
            Item { width: 1; height: 12 }
            Heading { text: qsTr("PLAYLISTS"); height: 24 }
            Repeater {
                model: PlaylistsModel {}
                Row_ {
                    required property string playlist
                    required property string name
                    required property int count
                    icon: Icons.list; label: name; number: side.count(count)
                    on: side.view === "playlist" && side.playlist === playlist
                    onClicked: side.playlistChosen(playlist)
                    onMenu: (from) => side.playlistMenu(playlist, name, from)
                }
            }
            Row_ {
                icon: Icons.plus; label: qsTr("New playlist"); ink: Tokens.sideAccent
                onClicked: side.newPlaylist()
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: flick.top; anchors.bottom: flick.bottom }

    Column {
        id: foot
        x: 20; anchors.bottom: parent.bottom; anchors.bottomMargin: 14
        width: parent.width - 40
        spacing: 2
        Text {
            width: parent.width; elide: Text.ElideRight
            text: qsTr("%1 songs · %2").arg(side.count(side.lib.songCount)).arg(side.lib.sizeText)
            color: Tokens.sideMuted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Text {
            width: parent.width; wrapMode: Text.WordWrap
            text: side.lib.scanning ? (side.lib.scanTotal > 0 ? qsTr("Reading %1 of %2 songs…").arg(side.count(side.lib.scanDone)).arg(side.count(side.lib.scanTotal))
                                                              : qsTr("Looking for new music…"))
                                    : qsTr("Watching Music for new files")
            color: Tokens.sideMuted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
}
