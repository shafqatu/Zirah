import QtQuick
import Zirah.Ui
import Zirah.Shell

// The card under the top bar's Now playing capsule (canvas board AudioPlayer,
// step "Mini & top bar"): which app plays, the cover (only from a file on this
// computer), the song, where it is, previous / play / next, and the other
// apps that play or are paused. A click on the cover or the song brings the
// app forward. The keyboard's media keys go to the same app.
Item {
    id: panel
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.popRadius === 0
    readonly property bool shown: Shell.openPanel === "media"
    readonly property var now: Media.current
    readonly property bool has: now.service !== undefined
    readonly property bool playing: now.status === "Playing"
    readonly property var others: Media.players.filter(p => p.service !== now.service).slice(0, 3)
    readonly property color accent: mono ? t.text : t.accent
    width: 380
    height: 330
    focus: true
    onShownChanged: Media.watch(shown)

    function clock(secs) {
        secs = Math.max(0, Math.floor(secs || 0))
        const h = Math.floor(secs / 3600), m = Math.floor(secs / 60) % 60, x = secs % 60
        return (h > 0 ? h + ":" + String(m).padStart(2, "0") : m) + ":" + String(x).padStart(2, "0")
    }

    Keys.onSpacePressed: Media.playPause()
    Keys.onLeftPressed: if (now.canPrevious) Media.previous()
    Keys.onRightPressed: if (now.canNext) Media.next()

    Column {
        id: col
        x: 16; y: 14
        width: parent.width - 32
        spacing: 12

        // Who plays, and where to open it
        Row {
            width: parent.width
            height: 20
            spacing: 7
            AppIcon { appId: panel.now.desktopEntry || ""; size: 18; anchors.verticalCenter: parent.verticalCenter; visible: panel.has }
            Text {
                width: parent.width - 25 - openApp.width
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                text: panel.has ? String(panel.now.name).toUpperCase() : qsTr("NOW PLAYING")
                color: panel.t.muted
                font.family: panel.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.3
            }
            Text {
                id: openApp
                visible: panel.has && panel.now.canRaise
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Open")
                color: panel.accent
                font.family: panel.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor
                            onClicked: { Media.raise(); Shell.closePanels() } }
            }
        }

        // The cover and the song
        Row {
            width: parent.width
            spacing: 12
            Rectangle {
                id: coverBox
                width: 84; height: 84
                radius: panel.square ? 0 : 8
                Accessible.role: Accessible.Button
                Accessible.name: panel.has ? qsTr("Open %1").arg(panel.now.name) : ""
                clip: true
                color: Qt.alpha(panel.t.text, 0.08)
                border.width: panel.mono ? 1 : 0
                border.color: panel.t.text
                Image {
                    id: cover
                    anchors.fill: parent
                    source: panel.now.art || ""
                    sourceSize: Qt.size(168, 168)
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    visible: status === Image.Ready
                }
                PathIcon {
                    visible: cover.status !== Image.Ready
                    anchors.centerIn: parent
                    size: 34; color: panel.t.muted
                    path: panel.now.video === true ? "M4 5h16v14H4z M8 5v14 M16 5v14 M4 9h4 M4 15h4 M16 9h4 M16 15h4" : "M9 18V6l10-2v12 M9 18a3 3 0 1 1-6 0a3 3 0 0 1 6 0z M19 16a3 3 0 1 1-6 0a3 3 0 0 1 6 0z"
                }
                MouseArea { id: coverMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; enabled: panel.has && panel.now.canRaise
                            onClicked: { Media.raise(); Shell.closePanels() } }
                HoverTip { target: coverBox; hovered: coverMouse.containsMouse; text: qsTr("Open %1").arg(panel.now.name) }
            }
            Column {
                width: parent.width - 96
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3
                Text { width: parent.width; elide: Text.ElideRight; maximumLineCount: 2; wrapMode: Text.Wrap
                       text: panel.has ? (panel.now.title || panel.now.name) : qsTr("Nothing is playing")
                       color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold }
                Text { width: parent.width; elide: Text.ElideRight; visible: text !== ""
                       text: panel.has ? [panel.now.artist, panel.now.album].filter(x => x).join(" · ") : qsTr("Music and videos you play show here, from any app.")
                       color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5) }
            }
        }

        // Where it is (a click jumps, when the app allows it). A song goes from
        // left to right in every language, as its buttons below (src/language)
        Row {
            width: parent.width
            spacing: 8
            property bool upright: true
            opacity: panel.has && panel.now.length > 0 ? 1 : 0.4
            Text { width: 40; text: panel.clock(Media.position); color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11); font.features: { "tnum": 1 } }
            Item {
                id: seekBar
                width: parent.width - 96; height: 12
                anchors.verticalCenter: parent.verticalCenter
                Accessible.role: Accessible.Slider
                Accessible.name: qsTr("Position")
                Rectangle { y: 4; width: parent.width; height: 4; radius: panel.square ? 0 : 2; color: Qt.alpha(panel.t.text, 0.14)
                            border.width: panel.mono ? 1 : 0; border.color: panel.t.text }
                Rectangle { y: 4; height: 4; radius: panel.square ? 0 : 2; color: panel.accent
                            width: panel.now.length > 0 ? parent.width * Math.min(1, Media.position / panel.now.length) : 0 }
                MouseArea {
                    id: seekMouse
                    anchors.fill: parent
                    enabled: panel.has && panel.now.canSeek && panel.now.length > 0
                    hoverEnabled: true
                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: (ev) => Media.setPosition(panel.now.length * ev.x / width)
                }
                HoverTip { target: seekBar; hovered: seekMouse.containsMouse; text: qsTr("Position") }
            }
            Text { width: 40; horizontalAlignment: Text.AlignRight; text: panel.now.length > 0 ? panel.clock(panel.now.length) : "–:––"
                   color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11); font.features: { "tnum": 1 } }
        }

        // Previous, play or pause, next
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 18
            property bool upright: true
            Repeater {
                model: [
                    { key: "prev", path: "M6 5v14 M19 5L9 12l10 7z", ok: panel.has && panel.now.canPrevious, name: qsTr("Previous"), keys: "Left" },
                    { key: "play", path: panel.playing ? "M8 5v14 M16 5v14" : "M8 5v14l11-7z", ok: panel.has, name: panel.playing ? qsTr("Pause") : qsTr("Play"), keys: "Space" },
                    { key: "next", path: "M18 5v14 M5 5l10 7-10 7z", ok: panel.has && panel.now.canNext, name: qsTr("Next", "track"), keys: "Right" }]
                delegate: Rectangle {
                    id: playButton
                    required property var modelData
                    readonly property bool big: modelData.key === "play"
                    width: big ? 42 : 32; height: width
                    anchors.verticalCenter: parent.verticalCenter
                    radius: panel.square ? 0 : width / 2
                    color: big ? panel.accent : (hit.containsMouse ? Qt.alpha(panel.t.text, 0.1) : "transparent")
                    opacity: modelData.ok ? 1 : 0.35
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData.name
                    PathIcon { anchors.centerIn: parent; size: big ? 18 : 17; lineWidth: big ? 2.6 : 2.2
                               color: big ? (panel.mono ? panel.t.popSolid : "#FFFFFF") : panel.t.text; path: modelData.path }
                    MouseArea {
                        id: hit
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: modelData.ok
                        cursorShape: Qt.PointingHandCursor
                        onClicked: modelData.key === "prev" ? Media.previous() : modelData.key === "next" ? Media.next() : Media.playPause()
                    }
                    // (the panel's own keys: Space, Left and Right)
                    HoverTip { target: playButton; hovered: hit.containsMouse; text: playButton.modelData.name + " (" + playButton.modelData.keys + ")" }
                }
            }
        }

        Rectangle { width: parent.width; height: 1; color: Qt.alpha(panel.t.text, 0.12) }

        // The other apps that play or are paused: a click shows that one here
        Column {
            width: parent.width
            spacing: 2
            Repeater {
                model: panel.others
                delegate: Rectangle {
                    required property var modelData
                    width: col.width; height: 26
                    radius: panel.square ? 0 : 6
                    color: row.containsMouse ? Qt.alpha(panel.t.text, 0.07) : "transparent"
                    Row {
                        x: 4; spacing: 7
                        anchors.verticalCenter: parent.verticalCenter
                        AppIcon { appId: modelData.desktopEntry || ""; size: 16; anchors.verticalCenter: parent.verticalCenter }
                        Text { text: modelData.name; color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                               anchors.verticalCenter: parent.verticalCenter }
                        Text { width: col.width - 140; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter
                               text: (modelData.status === "Playing" ? qsTr("Playing") : qsTr("Paused")) + (modelData.title ? " · " + modelData.title : "")
                               color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12) }
                    }
                    MouseArea { id: row; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: Media.choose(modelData.service) }
                }
            }
            Text {
                visible: panel.others.length === 0
                width: col.width
                wrapMode: Text.Wrap
                text: qsTr("Any app that plays sound shows here. The keyboard’s play, next and previous keys go to the one playing.")
                color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
    }
}
