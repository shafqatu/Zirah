import QtQuick
import Zirah.Ui
import Zirah.Recorder

// Quality & space: what one hour takes with each quality (measured, see
// presets.cpp), the file kind, and how many hours still fit on this disk.
SidePanel {
    id: panel
    title: qsTr("Quality")
    note: qsTr("what one hour takes")
    readonly property bool busy: Recorder.busy
    readonly property var byId: {
        const m = {}
        for (const p of Presets.list) m[p.id] = p
        return m
    }
    function mbText(id) {
        const p = byId[id]
        if (!p) return ""
        if (id === "lossless") return qsTr("%1–%2 MB").arg(Math.round(p.speechMBh / 10) * 10).arg(Math.round(p.musicMBh / 10) * 10)
        return qsTr("%1 MB").arg(Math.round(p.mbPerHour))
    }
    function hoursText(id, channels) {
        const h = Presets.hoursLeft(id, channels)
        return h >= 100 ? qsTr("%L1 hours").arg(Math.round(h / 100) * 100) : h >= 2 ? qsTr("%1 hours").arg(Math.round(h)) : qsTr("%1 minutes").arg(Math.round(h * 60))
    }
    Component.onCompleted: Presets.refresh()

    Repeater {
        model: [
            { id: "voice", sub: qsTr("talks, calls, notes") },
            { id: "smallest", sub: qsTr("very long talks") },
            { id: "music", sub: qsTr("instruments, singing") },
            { id: "lossless", sub: qsTr("every detail kept") }
        ]
        Rectangle {
            id: card
            required property var modelData
            readonly property var p: panel.byId[modelData.id] || ({})
            readonly property bool on: Recorder.quality === modelData.id
            width: parent.width; height: 62
            radius: Tokens.r
            color: on ? Tokens.sideAccentSoft : Tokens.sideCard
            border.width: on ? 2 : 1
            border.color: on ? Tokens.sideAccent : Tokens.sideCardBorder
            opacity: panel.busy && !on ? 0.55 : 1
            Text {
                id: name
                x: 10; y: 8
                text: card.p.name || ""
                color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold
            }
            Text {
                anchors.left: name.right; anchors.leftMargin: 6; anchors.baseline: name.baseline
                text: card.modelData.sub
                color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
            }
            Text {
                anchors.right: parent.right; anchors.rightMargin: 10; anchors.baseline: name.baseline
                text: panel.mbText(card.modelData.id)
                color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold
            }
            // The share of an hour of WAV it takes (square root, so the small ones show)
            Rectangle {
                x: 10; y: 30; width: parent.width - 20; height: 6
                radius: Tokens.square ? 0 : 3
                color: Tokens.track
                Rectangle {
                    width: parent.width * Math.min(1, Math.sqrt((card.p.mbPerHour || 0) / 690))
                    height: parent.height; radius: parent.radius
                    color: card.on ? Tokens.sideAccent : (Tokens.mono ? Tokens.monoInk : Tokens.dark ? Qt.rgba(1, 1, 1, 0.35) : "#94A3B8")
                }
            }
            Text {
                x: 10; y: 41
                text: card.p.detail || ""
                color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
            }
            MouseArea { anchors.fill: parent; enabled: !panel.busy; cursorShape: Qt.PointingHandCursor; onClicked: Recorder.quality = card.modelData.id }
            Accessible.role: Accessible.RadioButton
            Accessible.name: (p.name || "") + ", " + panel.mbText(modelData.id)
            Accessible.checked: on
        }
    }

    Text { topPadding: 6; text: qsTr("File kind"); color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
    Flow {
        width: parent.width
        spacing: 6
        Repeater {
            model: [{ id: "opus", label: qsTr("Opus · smallest") }, { id: "m4a", label: qsTr("M4A · plays everywhere") },
                    { id: "flac", label: qsTr("FLAC") }, { id: "wav", label: qsTr("WAV") }]
            Chip {
                required property var modelData
                text: modelData.label
                on: Recorder.kind === modelData.id
                enabled: !panel.busy
                onClicked: if (!panel.busy) Recorder.kind = modelData.id
            }
        }
    }

    // Room on this disk
    Rectangle {
        width: parent.width
        height: room.implicitHeight + 22
        radius: Tokens.r
        color: Tokens.tealSoft
        border.width: 1; border.color: Tokens.tealBorder
        Column {
            id: room
            x: 11; y: 11; width: parent.width - 22
            spacing: 5
            Item {
                width: parent.width; height: 18
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.2; path: "M2 12h2 M6 8v8 M10 5v14 M14 9v6 M18 7v10 M22 12h-2"; color: Tokens.teal }
                Text { x: 22; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Room on this disk"); color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
                Text { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: qsTr("%1 free").arg(Presets.freeText); color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            }
            Repeater {
                model: [{ id: "voice", ch: 1, label: qsTr("Voice") }, { id: "music", ch: 2, label: qsTr("Music") }, { id: "lossless", ch: 2, label: qsTr("Lossless") }]
                Item {
                    required property var modelData
                    width: parent.width; height: 18
                    Text { text: modelData.label; color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                    Text { anchors.right: parent.right; text: panel.hoursText(modelData.id, modelData.ch); color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold }
                }
            }
            Text {
                width: parent.width; wrapMode: Text.WordWrap
                text: qsTr("In Voice and Smallest, the pauses between words take almost no space.")
                color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
            }
        }
    }
}
