import QtQuick
import Zirah.Ui
import Zirah.Audio
import "AudioIcons.js" as Icons

// Now playing: a black stage with the cover's own colours blurred behind
// (a tiny copy of it drawn big: a blur that needs no shader), the cover, the
// song, its sound, and the words in time with the music, the line being sung
// bright. Click a line to go there.
Item {
    id: stage
    property bool compact: false               // a side panel is open beside it
    readonly property var now: AudioApp.nowPlaying
    readonly property var lyrics: AudioApp.lyrics

    // The blur: the 128 px cover read at 12 px and stretched
    Image {
        anchors.fill: parent
        source: stage.now.artUrl || ""
        sourceSize: Qt.size(12, 12)
        fillMode: Image.PreserveAspectCrop
        smooth: true
        opacity: Tokens.mono ? 0 : 0.85
    }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: Tokens.mono ? "#000000" : Qt.rgba(0, 0, 0, 0.25) }
            GradientStop { position: 0.55; color: Tokens.mono ? "#000000" : Qt.rgba(0, 0, 0, 0.45) }
            GradientStop { position: 1; color: Tokens.mono ? "#000000" : Qt.rgba(0, 0, 0, 0.78) }
        }
    }

    readonly property real coverSize: Math.max(160, Math.min(compact ? 250 : 330, height - 230, width * 0.36))

    Item {
        id: left
        x: Math.max(24, width > 0 ? stage.width * 0.035 : 36)
        y: Math.max(20, (stage.height - 110 - coverSize - 120) / 2 + 10)
        width: stage.coverSize
        height: stage.coverSize + 130
        Cover {
            id: art
            width: stage.coverSize; height: width
            radius: Tokens.square ? 0 : 6
            source: stage.now.artUrlLarge || ""
        }
        Column {
            anchors.top: art.bottom; anchors.topMargin: 14
            // (as wide as the cover: the words beside it start just past it)
            width: art.width
            spacing: 4
            Text {
                width: parent.width; elide: Text.ElideRight
                text: stage.now.title || qsTr("Nothing playing")
                color: "#FFFFFF"
                font.family: Theme.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold
            }
            Text {
                width: parent.width; elide: Text.ElideRight
                text: stage.now.artist ? stage.now.artist + (stage.now.album ? " · " + stage.now.album + (stage.now.year > 0 ? " (" + stage.now.year + ")" : "") : "") : ""
                color: Qt.rgba(1, 1, 1, 0.78)
                font.family: Theme.t.font; font.pixelSize: Theme.fs(14)
            }
            Flow {
                width: parent.width
                spacing: 6
                topPadding: 8
                TagLabel { onStage: true; visible: (stage.now.quality || "") !== ""; text: stage.now.quality || "" }
                TagLabel {
                    onStage: true
                    visible: AudioApp.player.replayGain !== "off"
                    text: AudioApp.player.replayGain === "album" ? qsTr("Album loudness") : qsTr("Song loudness")
                }
                TagLabel { onStage: true; visible: stage.lyrics.file !== ""; text: qsTr("Lyrics: %1").arg(stage.lyrics.file) }
                TagLabel { onStage: true; visible: AudioApp.casting; text: qsTr("On %1").arg(AudioApp.cast.deviceName) }
            }
            Rectangle {
                visible: stage.now.canAddToLibrary === true
                width: addText.implicitWidth + 24; height: 28
                radius: Tokens.square ? 0 : 7
                color: "transparent"; border.width: 1; border.color: Qt.rgba(1, 1, 1, 0.5)
                Text { id: addText; anchors.centerIn: parent; text: qsTr("Add to library"); color: "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Accessible.role: Accessible.Button; Accessible.name: qsTr("Add to library")
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: AudioApp.addToLibrary(stage.now.path) }
            }
        }
    }

    // The words
    Item {
        id: words
        x: left.x + left.width + Math.max(28, stage.width * 0.03)
        y: 20
        width: stage.width - x - 24
        height: stage.height - 120
        clip: true
        ListView {
            id: lines
            anchors.fill: parent
            visible: stage.lyrics.lines.length > 0
            model: stage.lyrics.lines
            interactive: !stage.lyrics.synced
            currentIndex: stage.lyrics.current
            highlightRangeMode: stage.lyrics.synced ? ListView.ApplyRange : ListView.NoHighlightRange
            preferredHighlightBegin: height * 0.36
            preferredHighlightEnd: height * 0.5
            highlightMoveDuration: Theme.reduceMotion ? 0 : 400
            topMargin: stage.lyrics.synced ? height * 0.3 : 12
            bottomMargin: height * 0.3
            delegate: Text {
                id: line
                required property int index
                required property var modelData
                readonly property bool now: stage.lyrics.synced && index === stage.lyrics.current
                readonly property bool past: stage.lyrics.synced && index < stage.lyrics.current
                readonly property int away: stage.lyrics.synced ? Math.abs(index - Math.max(0, stage.lyrics.current)) : 0
                width: lines.width
                topPadding: 5; bottomPadding: 5
                wrapMode: Text.WordWrap
                text: modelData.text === "" ? "♪" : modelData.text
                color: "#FFFFFF"
                opacity: !stage.lyrics.synced ? 0.9 : now ? 1 : past ? 0.38 : Math.max(0.38, 0.85 - (away - 1) * 0.22)
                font.family: Theme.t.font
                font.pixelSize: Theme.fs(now ? 27 : (stage.lyrics.synced ? 20 : 17))
                font.weight: now ? Font.Bold : Font.DemiBold
                Accessible.role: Accessible.StaticText
                Accessible.name: text
                MouseArea {
                    anchors.fill: parent
                    enabled: stage.lyrics.synced && line.modelData.time >= 0
                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: AudioApp.seekTo(line.modelData.time)
                }
            }
        }
        Column {
            visible: stage.lyrics.lines.length === 0 && (stage.now.title || "") !== ""
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            spacing: 8
            PathIcon { size: 34; lineWidth: 1.5; path: Icons.lyrics; color: Qt.rgba(1, 1, 1, 0.5) }
            Text { text: qsTr("No words for this song"); color: Qt.rgba(1, 1, 1, 0.85); font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
            Text {
                width: Math.min(parent.width, 380); wrapMode: Text.WordWrap
                text: qsTr("Put a .lrc file with the same name beside the song, or add the words in Edit tags.")
                color: Qt.rgba(1, 1, 1, 0.6)
                font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
            }
        }
    }
}
