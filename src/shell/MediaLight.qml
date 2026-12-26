import QtQuick
import Zirah.Ui
import Zirah.Shell

// Now playing in the top bar (canvas board AudioPlayer, step "Mini & top
// bar"): a quiet capsule with the song and who sings it, from whichever app
// plays (Zirah Audio, Zirah Video, Firefox…, media.cpp). The button at its
// end plays and pauses; a click on the words opens the card
// (NowPlayingPanel.qml). Hidden while nothing plays or is paused; on a narrow
// screen only the note (a film for a video) and the button stay.
Row {
    id: light
    property var sz: ({ cap: 26, font: 13 })
    property bool compact: false
    signal act(string action)
    spacing: 5
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray"
    readonly property bool night: t.night === true

    readonly property var now: Media.current
    readonly property bool shown: now.service !== undefined && (now.status === "Playing" || now.status === "Paused")
    readonly property bool playing: now.status === "Playing"
    readonly property string words: !shown ? "" : now.artist ? qsTr("%1 · %2").arg(now.title || now.name).arg(now.artist) : (now.title || now.name)
    readonly property color ink: t.barText
    readonly property color tint: mono ? "transparent" : Qt.alpha(t.barText, light.hover ? 0.16 : 0.1)
    // In full, also while compact: the bar fits its items by it, and mustn't feed that
    // back on itself, so it's made of what never changes with the bar's level
    readonly property real fullWidth: shown ? note.width + Math.min(song.implicitWidth, 220) + playPause.width + 2 * inner.spacing + 12 : 0
    // (and without the words, as the bar's level 2 and tighter show it)
    readonly property real compactWidth: shown ? note.width + playPause.width + inner.spacing + 12 : 0

    property bool hover: open.containsMouse || button.containsMouse

    Item {
        id: cap
        visible: light.shown
        width: visible ? inner.implicitWidth + 12 : 0
        height: light.sz.cap
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Now playing: %1").arg(light.words)

        Rectangle {
            anchors.fill: parent
            radius: light.square ? 0 : light.mono ? 3 : height / 2
            color: light.tint
            border.width: light.mono || light.square ? 1 : 0
            border.color: light.mono ? (light.night ? "#FFFFFF" : "#000000") : Qt.alpha(light.ink, 0.35)
        }
        MouseArea {
            id: open
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: light.act("media")
        }
        HoverTip { target: open; hovered: open.containsMouse && !button.containsMouse; text: cap.Accessible.name }
        Row {
            id: inner
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            PathIcon {
                id: note
                anchors.verticalCenter: parent.verticalCenter
                size: 14; color: light.ink
                // A film for a video (Zirah Video, mpv…: media.cpp; the Doctor's film sign), else a note
                path: light.now.video === true ? "M4 5h16v14H4z M8 5v14 M16 5v14 M4 9h4 M4 15h4 M16 9h4 M16 15h4"
                                               : "M9 18V6l10-2v12 M9 18a3 3 0 1 1-6 0a3 3 0 0 1 6 0z M19 16a3 3 0 1 1-6 0a3 3 0 0 1 6 0z"
            }
            Text {
                id: song
                visible: !light.compact
                width: Math.min(implicitWidth, 220)
                elide: Text.ElideRight
                anchors.verticalCenter: parent.verticalCenter
                text: light.words
                color: light.ink
                font.family: light.t.font; font.pixelSize: Theme.fs(light.sz.font - 0.5); font.weight: Font.Medium
            }
            // Play or pause, without opening anything
            Rectangle {
                id: playPause
                anchors.verticalCenter: parent.verticalCenter
                width: light.sz.cap - 8; height: width
                radius: light.square ? 0 : light.mono ? 2 : width / 2
                color: Qt.alpha(light.ink, button.containsMouse ? 0.28 : 0.16)
                Accessible.role: Accessible.Button
                Accessible.name: light.playing ? qsTr("Pause") : qsTr("Play")
                PathIcon {
                    anchors.centerIn: parent
                    size: 11; color: light.ink; lineWidth: 3
                    path: light.playing ? "M8 5v14 M16 5v14" : "M8 5v14l11-7z"
                }
                MouseArea {
                    id: button
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: Media.playPause()
                }
                HoverTip { target: button; hovered: button.containsMouse; text: playPause.Accessible.name }
            }
        }
    }
}
