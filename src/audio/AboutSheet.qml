import QtQuick
import Zirah.Ui
import Zirah.Audio
import "AudioIcons.js" as Icons

// What Zirah Audio plays, and the walls around it.
Item {
    id: about
    property bool embedded: false          // --screenshot: the window's whole content
    signal closeClicked()

    component Group: Rectangle {
        id: g
        property string icon: ""
        property string title: ""
        property string note: ""
        property color tint: "#8B5CF6"
        property var items: []
        width: parent.width
        height: gCol.height + 20
        radius: Tokens.r
        color: Tokens.mono ? "#FFFFFF" : Qt.rgba(tint.r, tint.g, tint.b, Theme.t.dark ? 0.14 : 0.08)
        border.width: 1; border.color: Tokens.mono ? "#000000" : Qt.rgba(tint.r, tint.g, tint.b, 0.3)
        Column {
            id: gCol
            x: 12; y: 10; width: parent.width - 24
            spacing: 8
            Row {
                spacing: 8
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2; path: g.icon; color: Tokens.mono ? "#000000" : g.tint }
                Text { anchors.verticalCenter: parent.verticalCenter; text: g.title; color: Tokens.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                Text { anchors.verticalCenter: parent.verticalCenter; text: g.note; color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            }
            Flow {
                width: parent.width
                spacing: 6
                Repeater {
                    model: g.items
                    Rectangle {
                        required property string modelData
                        width: itemText.implicitWidth + 16; height: 22
                        radius: Tokens.square ? 0 : 4
                        color: Tokens.mono ? "#FFFFFF" : Theme.t.dark ? Qt.rgba(0, 0, 0, 0.2) : Qt.rgba(1, 1, 1, 0.75)
                        border.width: 1; border.color: Tokens.mono ? "#000000" : Qt.rgba(g.tint.r, g.tint.g, g.tint.b, 0.4)
                        Text {
                            id: itemText
                            anchors.centerIn: parent
                            text: parent.modelData
                            color: Tokens.mono ? "#000000" : Theme.t.dark ? Qt.lighter(g.tint, 1.5) : Qt.darker(g.tint, 1.3)
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                        }
                    }
                }
            }
        }
    }
    component Wall: Rectangle {
        id: w
        property string icon: ""
        property string title: ""
        property string text: ""
        property color tint: "#16A34A"
        width: parent.width
        height: wCol.height + 18
        radius: Tokens.r
        color: Tokens.mono ? "#FFFFFF" : Qt.rgba(tint.r, tint.g, tint.b, Theme.t.dark ? 0.14 : 0.08)
        border.width: 1; border.color: Tokens.mono ? "#000000" : Qt.rgba(tint.r, tint.g, tint.b, 0.35)
        Rectangle {
            x: 10; y: 10; width: 22; height: 22; radius: Tokens.square ? 0 : 5
            color: Tokens.mono ? "#000000" : w.tint
            PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 2.2; path: w.icon; color: "#FFFFFF" }
        }
        Column {
            id: wCol
            x: 42; y: 9; width: parent.width - 52
            spacing: 2
            Text { width: parent.width; wrapMode: Text.WordWrap; text: w.title; color: Tokens.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
            Text { width: parent.width; wrapMode: Text.WordWrap; text: w.text; color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
        }
    }

    Flickable {
        id: leftFlick
        x: 18; y: 16
        width: parent.width - 18 - (wallsBox.visible ? wallsBox.width + 16 + 22 : 18)
        height: parent.height - 32
        contentHeight: leftCol.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: leftCol
            width: leftFlick.width
            spacing: 10
            Row {
                spacing: 10
                Text { text: qsTr("Every common kind of music file"); color: Tokens.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.Bold }
                Text { y: 5; text: qsTr("through Debian 13's FFmpeg 7.1, already in Zirah"); color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
            }
            Group { icon: Icons.disc; title: qsTr("Lossless"); note: qsTr("every bit as recorded"); tint: "#8B5CF6"
                    items: ["FLAC", "ALAC (Apple Lossless)", "WAV", "AIFF", "APE (Monkey's Audio)", "WavPack", "TTA"] }
            Group { icon: Icons.note; title: qsTr("Compressed"); note: qsTr("smaller files"); tint: "#2563EB"
                    items: ["MP3", "AAC · M4A", "Opus", "Ogg Vorbis", "WMA", "Musepack", "AC-3"] }
            Group { icon: Icons.wave; title: qsTr("High resolution"); note: qsTr("up to 32-bit and 384 kHz"); tint: "#EA580C"
                    items: ["24-bit / 192 kHz", "DSD (DSF, DFF)", "DSD64 to DSD256"] }
            Group { icon: Icons.list; title: qsTr("Lists, words and pictures"); note: qsTr("read from the files themselves"); tint: "#0D9488"
                    items: ["M3U · M3U8", "PLS", qsTr(".lrc lyrics"), qsTr("Lyrics in the file"), qsTr("Cover art in the file"), "cover.jpg · folder.jpg", qsTr("ReplayGain tags")] }
            Text {
                width: parent.width; wrapMode: Text.WordWrap
                textFormat: Text.StyledText
                text: "<b>" + qsTr("DSD:") + "</b> " + qsTr("turned into high-resolution PCM on this computer (no direct DSD to a DAC)") + "<br>"
                      + "<b>" + qsTr("CUE sheets:") + "</b> " + qsTr("one big file with a .cue: not in the first version") + "<br>"
                      + "<b>" + qsTr("Bought with locks (DRM):") + "</b> " + qsTr("old iTunes M4P songs and Audible books don't play")
                color: Tokens.ink
                lineHeight: 1.3
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
    }
    Column {
        id: wallsBox
        visible: about.width > 640
        anchors.right: parent.right; anchors.rightMargin: 16
        y: 16
        width: 280
        spacing: 10
        Text { text: qsTr("Walls around it"); color: Tokens.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold }
        Text {
            width: parent.width; wrapMode: Text.WordWrap
            text: qsTr("Music files come from anywhere, so Zirah Audio runs inside an AppArmor wall, like Zirah Video and Zirah Reader.")
            color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
        Wall { icon: Icons.folder; tint: "#16A34A"; title: qsTr("Your music, and the tags you change"); text: qsTr("Reads your files and drives; writes only tags, playlists and its own library") }
        Wall { icon: Icons.netOff; tint: "#DC2626"; title: qsTr("A song can't call home"); text: qsTr("No network at all: no cover or lyrics look-ups, nothing about what you play leaves") }
        Wall { icon: Icons.shield; tint: "#2563EB"; title: qsTr("Tags read behind a second wall"); text: qsTr("A sealed reader opens each file's tags and pictures; a booby-trapped file reaches nothing") }
        Wall { icon: Icons.key; tint: "#DC2626"; title: qsTr("Not your keys or passwords"); text: qsTr("~/.ssh, ~/.gnupg, the keyring and browser data stay shut") }
        Wall { icon: Icons.upload; tint: "#2563EB"; title: qsTr("Casting, only when you pick a screen"); text: qsTr("Cast plays the song from this computer to your TV or speaker on your network") }
    }
    IconButton {
        visible: !about.embedded
        anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 8
        icon: Icons.close; tip: qsTr("Close"); ink: Tokens.ink; hoverBg: Tokens.rowHover
        onClicked: about.closeClicked()
    }
}
