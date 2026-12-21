import QtQuick
import Zirah.Ui
import Zirah.Video
import "VideoIcons.js" as Icons

// What Zirah Video plays, what does the decoding, what can't play (anything
// locked), and the walls round the player.
Item {
    id: sheet
    signal closed()
    readonly property var c: Theme.c
    readonly property var t: Theme.t

    Rectangle { anchors.fill: parent; color: sheet.t.ovBg; MouseArea { anchors.fill: parent; onClicked: sheet.closed() } }
    component Group: Rectangle {
        id: g
        property string title: ""
        property string note: ""
        property string icon: ""
        property color hue: "#2563EB"
        property var items: []
        width: parent ? parent.width : 300
        height: gcol.implicitHeight + 20
        radius: sheet.c.radius
        color: Tokens.mono ? "#FFFFFF" : sheet.t.dark ? Qt.rgba(hue.r, hue.g, hue.b, 0.13) : Qt.rgba(hue.r, hue.g, hue.b, 0.07)
        border.width: 1; border.color: Tokens.mono ? "#000000" : Qt.rgba(hue.r, hue.g, hue.b, 0.35)
        Column {
            id: gcol
            x: 10; y: 10; width: parent.width - 20; spacing: 7
            Row {
                spacing: 7
                Rectangle {
                    width: 22; height: 22; radius: Tokens.square ? 0 : 5
                    color: Tokens.mono ? "#000000" : g.hue
                    PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 2.3; path: g.icon; color: "#FFFFFF" }
                }
                Text { id: groupTitle; anchors.verticalCenter: parent.verticalCenter; text: g.title; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                Text { anchors.verticalCenter: parent.verticalCenter; width: Math.max(0, gcol.width - 22 - groupTitle.implicitWidth - 14); elide: Text.ElideRight; text: g.note; color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11) }
            }
            Flow {
                width: parent.width
                spacing: 4
                Repeater {
                    model: g.items
                    delegate: Rectangle {
                        required property var modelData
                        width: chipText.implicitWidth + 12; height: 21
                        radius: Tokens.square ? 0 : 4
                        color: Tokens.mono ? "#FFFFFF" : sheet.t.dark ? Qt.rgba(g.hue.r, g.hue.g, g.hue.b, 0.22) : Qt.rgba(1, 1, 1, 0.85)
                        border.width: 1; border.color: Tokens.mono ? "#000000" : Qt.rgba(g.hue.r, g.hue.g, g.hue.b, 0.45)
                        Text { id: chipText; anchors.centerIn: parent; text: modelData; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                    }
                }
            }
        }
    }

    Rectangle {
        id: card
        anchors.centerIn: parent
        width: Math.min(parent.width - 40, 960); height: Math.min(parent.height - 40, 600)
        radius: sheet.c.radius
        color: sheet.t.cSolid !== undefined ? (Qt.color(sheet.t.cBg).a < 0.95 ? sheet.t.cSolid : sheet.t.cBg) : sheet.c.bg
        border.width: 1; border.color: sheet.t.popBorder
        MouseArea { anchors.fill: parent }

        Text {
            x: 20; y: 16
            text: qsTr("Practically every video you have")
            color: sheet.c.text
            font.family: sheet.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.Bold
        }
        Text {
            x: 20; y: 42
            text: qsTr("Debian 13's FFmpeg 7.1 decodes all of these.")
            color: sheet.c.muted
            font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
        }
        IconButton {
            anchors.right: parent.right; anchors.rightMargin: 10; y: 12
            icon: Icons.close; tip: qsTr("Close"); size: 30; iconSize: 15
            ink: sheet.c.muted; hoverBg: sheet.c.hover
            onClicked: sheet.closed()
        }
        Flickable {
            id: flick
            x: 20; y: 70; width: card.width - 40; height: card.height - 86
            contentHeight: body.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Row {
                id: body
                width: flick.width
                spacing: 16
                Column {
                    width: (parent.width - 16) * 0.64
                    spacing: 10
                    Row {
                        width: parent.width; spacing: 10
                        Group { width: (parent.width - 10) / 2; title: qsTr("Video"); note: qsTr("every common codec"); icon: Icons.film; hue: "#DC2626"
                            items: ["H.264", "HEVC (H.265)", "AV1", "VP9", "VP8", "MPEG-2", "MPEG-4 · DivX · Xvid", "ProRes", "DNxHD", "VC-1 · WMV", "Theora", "RealVideo"] }
                        Group { width: (parent.width - 10) / 2; title: qsTr("Sound"); note: qsTr("surround mixed down when needed"); icon: Icons.audio; hue: "#7C3AED"
                            items: ["AAC", "MP3", "Opus", "Vorbis", "FLAC", "ALAC", "AC-3 · E-AC-3", "DTS (core of DTS-HD)", "TrueHD", "WMA", "PCM"] }
                    }
                    Row {
                        width: parent.width; spacing: 10
                        Group { width: (parent.width - 10) / 2; title: qsTr("Files"); note: qsTr("the box the video comes in"); icon: Icons.folder; hue: "#0D9488"
                            items: ["MP4 · M4V", "MKV", "WebM", "AVI", "MOV", "MPEG-TS · M2TS", "FLV", "WMV · ASF", "OGG", "3GP", "VOB"] }
                        Group { width: (parent.width - 10) / 2; title: qsTr("Streams and discs"); note: qsTr("titles play, menus don't"); icon: Icons.globe; hue: "#2563EB"
                            items: [qsTr("Web links (http, https)"), "HLS", "DASH", qsTr("RTSP cameras"), qsTr("Unlocked DVD copies"), qsTr("Unlocked Blu-ray copies"), qsTr("ISO files")] }
                    }
                    // Who decodes
                    Rectangle {
                        width: parent.width; height: hw.implicitHeight + 20
                        radius: sheet.c.radius
                        color: sheet.c.card; border.width: 1; border.color: sheet.c.cardBorder
                        Column {
                            id: hw
                            x: 10; y: 10; width: parent.width - 20; spacing: 6
                            Row {
                                spacing: 8
                                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.1; path: Icons.chip; color: sheet.c.accent }
                                Text { text: qsTr("Hardware decoding"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: VideoApp.player.video.hwdec ? qsTr("· now: the graphics chip (%1)").arg(VideoApp.player.video.hwdec)
                                                                       : qsTr("· now: the processor")
                                    color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
                                }
                            }
                            Grid {
                                columns: 4; columnSpacing: 10; rowSpacing: 4
                                width: parent.width
                                Repeater {
                                    model: [
                                        { a: qsTr("AMD Radeon"), b: qsTr("Mesa's driver, already in Zirah") },
                                        { a: qsTr("Intel"), b: qsTr("Debian's free Intel media driver") },
                                        { a: qsTr("NVIDIA"), b: qsTr("with the NVIDIA add-on and its own driver") },
                                        { a: qsTr("VMs and most ARM boards"), b: qsTr("the processor decodes; 4K HEVC may stutter") }
                                    ]
                                    delegate: Column {
                                        required property var modelData
                                        width: (hw.width - 30) / 4
                                        Text { width: parent.width; wrapMode: Text.WordWrap; text: modelData.a; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                                        Text { width: parent.width; wrapMode: Text.WordWrap; text: modelData.b; color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11) }
                                    }
                                }
                            }
                        }
                    }
                    // What can't play
                    Rectangle {
                        width: parent.width; height: wont.implicitHeight + 20
                        radius: sheet.c.radius
                        color: Tokens.badSoft; border.width: 1; border.color: Tokens.bad
                        Column {
                            id: wont
                            x: 10; y: 10; width: parent.width - 20; spacing: 5
                            Row {
                                spacing: 7
                                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.2; path: Icons.lock; color: Tokens.bad }
                                Text { text: qsTr("What won't play: anything locked (DRM)"); color: Tokens.bad; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                            }
                            Repeater {
                                model: [
                                    qsTr("<b>Netflix, Disney+, Prime Video:</b> locked streams play only in a web browser that can unlock them."),
                                    qsTr("<b>Shop-bought DVDs:</b> locked with CSS; the unlocking library (libdvdcss) isn't in Debian."),
                                    qsTr("<b>Shop-bought Blu-rays:</b> locked with AACS keys Zirah doesn't have."),
                                    qsTr("<b>Films bought from online shops:</b> locked to the shop's own app.")
                                ]
                                delegate: Text {
                                    required property var modelData
                                    width: wont.width; wrapMode: Text.WordWrap; textFormat: Text.StyledText
                                    text: modelData
                                    color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
                                }
                            }
                        }
                    }
                }
                // The walls
                Column {
                    width: (parent.width - 16) * 0.36
                    spacing: 8
                    Text { text: qsTr("Walls round every video"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                    Text {
                        width: parent.width; wrapMode: Text.WordWrap
                        text: qsTr("Video files and streams come from anywhere, so Zirah Video plays them behind its own AppArmor profile.")
                        color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    Repeater {
                        model: [
                            { k: "ok", i: Icons.folder, a: qsTr("Your videos, and where it saves"), b: qsTr("Reads your files and drives; saves frames and clips into Pictures and Videos") },
                            { k: "bad", i: Icons.netOff, a: qsTr("A file can't call home"), b: qsTr("Files play with network protocols off, so a playlist hidden inside one can't reach the internet") },
                            { k: "info", i: Icons.globe, a: qsTr("Web addresses only when you open one"), b: qsTr("“Open a web address…” plays the link you give it; OpenSnitch still asks the first time") },
                            { k: "bad", i: Icons.key, a: qsTr("Not your keys or passwords"), b: qsTr("~/.ssh, ~/.gnupg, the keyring and browser data stay shut") },
                            { k: "bad", i: Icons.prog, a: qsTr("Starts no programs"), b: qsTr("No scripts or downloaders; “Open with” goes through Zirah's launcher") }
                        ]
                        delegate: Rectangle {
                            id: wall
                            required property var modelData
                            readonly property color tone: modelData.k === "ok" ? Tokens.ok : modelData.k === "bad" ? Tokens.bad : sheet.c.accent
                            width: parent.width; height: wcol.implicitHeight + 14
                            radius: Tokens.square ? 0 : 8
                            color: modelData.k === "ok" ? Tokens.okSoft : modelData.k === "bad" ? Tokens.badSoft : Tokens.sideAccentSoft
                            border.width: 1; border.color: Tokens.mono ? "#000000" : Qt.rgba(tone.r, tone.g, tone.b, 0.45)
                            Rectangle {
                                x: 8; y: 8; width: 22; height: 22; radius: Tokens.square ? 0 : 5
                                color: parent.tone
                                PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 2.3; path: wall.modelData.i; color: Tokens.mono ? "#FFFFFF" : "#FFFFFF" }
                            }
                            Column {
                                id: wcol
                                x: 38; y: 7; width: parent.width - 46; spacing: 1
                                Text { width: parent.width; wrapMode: Text.WordWrap; text: modelData.a; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                                Text { width: parent.width; wrapMode: Text.WordWrap; text: modelData.b; color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11) }
                            }
                        }
                    }
                    Rectangle {
                        width: parent.width; height: eng.implicitHeight + 16
                        radius: Tokens.square ? 0 : 8
                        color: sheet.c.card; border.width: 1; border.color: sheet.c.cardBorder
                        Text {
                            id: eng
                            x: 9; y: 8; width: parent.width - 18; wrapMode: Text.WordWrap; textFormat: Text.StyledText
                            text: qsTr("<b>The engine:</b> libmpv (mpv 0.40) on Debian 13's FFmpeg 7.1, with libass for styled subtitles and libplacebo for scaling and HDR, drawn inside Zirah Video's own Qt Quick window.")
                            color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                }
            }
        }
    }
}
