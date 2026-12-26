import QtQuick
import Zirah.Ui
import Zirah.Video
import "VideoIcons.js" as Icons

// Sound and speed: the language or the commentary, where the sound goes, how
// loud, sound earlier or later, evening out loud and quiet for late evenings,
// and the speed (voices keep their pitch).
SidePanel {
    id: panel
    required property var player
    signal deviceMenu(Item from)
    title: qsTr("Sound")

    Column {
        width: parent.width
        spacing: 2
        Repeater {
            model: panel.player.audioTracks
            delegate: RadioRow {
                required property var modelData
                label: modelData.title
                detail: modelData.detail
                badge: modelData.badge
                checked: panel.player.aid === modelData.id
                onClicked: panel.player.setAudioTrack(modelData.id)
            }
        }
        Text {
            visible: panel.player.audioTracks.length === 0
            text: qsTr("This video has no sound.")
            color: Tokens.sideMuted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    // "Plays on" and the speakers' box: side by side, or the words above the
    // box when they'd leave it too narrow to read
    Item {
        id: deviceRow
        readonly property real boxX: Math.max(70, playsOn.implicitWidth + 10)
        readonly property bool stacked: width - boxX < 150
        width: parent.width; height: stacked ? playsOn.implicitHeight + 4 + 30 : 30
        visible: panel.player.audioDevices.length > 2
        Text { id: playsOn; y: deviceRow.stacked ? 0 : (30 - height) / 2; text: qsTr("Plays on", "over the speakers and headphones the sound can come out of"); color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
        Rectangle {
            id: deviceBox
            x: deviceRow.stacked ? 0 : deviceRow.boxX; y: deviceRow.stacked ? playsOn.implicitHeight + 4 : 0
            width: parent.width - x; height: 30
            radius: Tokens.smallR
            color: Theme.c.fieldBg
            border.width: 1; border.color: Theme.c.fieldBorder
            Text {
                x: 10; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 34
                elide: Text.ElideRight
                text: {
                    for (const d of panel.player.audioDevices) if (d.name === panel.player.audioDevice) return d.name === "auto" ? qsTr("Wherever sound goes now") : d.description
                    return qsTr("Wherever sound goes now")
                }
                color: Theme.c.fieldText
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
            PathIcon { anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.4; path: "M6 9l6 6 6-6"; color: Theme.c.fieldText }
            Accessible.role: Accessible.Button; Accessible.name: qsTr("Where the sound plays")
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: panel.deviceMenu(deviceBox) }
        }
    }
    PanelSlider {
        label: qsTr("Volume")
        valueText: Math.round(panel.player.volume) + "%"
        value: panel.player.volume; from: 0; to: 150; step: 5
        onMoved: (v) => panel.player.setVolume(v)
    }
    PanelSlider {
        label: qsTr("Sound earlier or later")
        valueText: panel.player.audioDelay === 0 ? qsTr("0 ms") : (panel.player.audioDelay > 0 ? "+" : "−") + Math.round(Math.abs(panel.player.audioDelay) * 1000) + " ms"
        value: panel.player.audioDelay * 1000; from: -1000; to: 1000; step: 25; centered: true
        onMoved: (v) => panel.player.setAudioDelay(v / 1000)
    }

    // Evening out loud and quiet, with a picture of what it does
    Rectangle {
        width: parent.width; height: even.implicitHeight + 22
        radius: Tokens.r
        color: panel.player.evenLoudness ? Tokens.sideAccentSoft : Tokens.sideCard
        border.width: 1; border.color: panel.player.evenLoudness ? Tokens.sideAccent : Tokens.sideCardBorder
        Column {
            id: even
            x: 11; y: 11; width: parent.width - 22
            spacing: 8
            Item {
                width: parent.width; height: Math.max(36, evenText.implicitHeight)
                PathIcon { y: 2; size: 16; lineWidth: 2.1; path: Icons.moon; color: Tokens.sideAccent }
                Column {
                    id: evenText
                    x: 24; width: parent.width - 24 - 48
                    Text { width: parent.width; wrapMode: Text.WordWrap; text: qsTr("Even out loud and quiet"); color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.WordWrap; text: qsTr("Bangs come down, whispers come up: for late at night."); color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                Toggle {
                    anchors.right: parent.right; y: 2
                    checked: panel.player.evenLoudness
                    name: qsTr("Even out loud and quiet")
                    onToggled: (on) => VideoApp.set("evenLoudness", on)
                }
            }
            // A wave before (faint) and after
            Canvas {
                id: wave
                width: parent.width; height: 34
                readonly property bool on: panel.player.evenLoudness
                readonly property color before: Tokens.mono ? "#888888" : Qt.rgba(Tokens.sideMuted.r, Tokens.sideMuted.g, Tokens.sideMuted.b, 0.35)
                readonly property color after: Tokens.sideAccent
                onOnChanged: requestPaint()
                onWidthChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.reset()
                    const mid = height / 2
                    const n = 90
                    const amp = (i) => {
                        const t = i / n
                        return 0.18 + 0.8 * Math.pow(Math.abs(Math.sin(t * 9.3) * Math.sin(t * 2.1 + 0.7)), 1.6) + (i % 17 === 0 ? 0.25 : 0)
                    }
                    for (const pass of [0, 1]) {
                        ctx.beginPath()
                        for (let i = 0; i <= n; ++i) {
                            let a = Math.min(1, amp(i))
                            if (pass === 1) a = on ? 0.35 + 0.3 * a : a
                            const x = i * width / n, h = a * (mid - 1)
                            ctx.moveTo(x, mid - h); ctx.lineTo(x, mid + h)
                        }
                        ctx.lineWidth = Math.max(1, width / n - 1)
                        ctx.strokeStyle = pass === 0 ? before : after
                        if (pass === 1 && !on) break
                        ctx.stroke()
                    }
                }
            }
        }
    }

    PanelTitle { text: qsTr("Speed") }
    ChoiceRow {
        options: [{ label: "½×", value: 0.5 }, { label: "¾×", value: 0.75 }, { label: "1×", value: 1 }, { label: "1¼×", value: 1.25 }, { label: "1½×", value: 1.5 }, { label: "2×", value: 2 }]
        current: Math.round(panel.player.speed * 100) / 100
        onPicked: (v) => panel.player.setSpeed(v)
    }
    Text {
        width: parent.width
        wrapMode: Text.WordWrap
        text: qsTr("Voices keep their pitch at every speed. 5.1 and 7.1 tracks are mixed down for two speakers or headphones.")
        color: Tokens.sideMuted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
    }
}
