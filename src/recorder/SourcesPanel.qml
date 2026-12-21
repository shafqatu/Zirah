import QtQuick
import Zirah.Ui
import Zirah.Recorder
import "RecorderIcons.js" as Icons

// Sources: what to record from, each with its level live (while the panel
// shows), the microphone's level, and three switches.
SidePanel {
    id: panel
    title: qsTr("Record from")
    readonly property bool busy: Recorder.busy

    // The microphones, then this computer's sound, then both. The list only
    // changes when the sources do: each row reads its level live (levelOf),
    // so the rows aren't made again ten times a second under the pointer
    readonly property var rows: {
        const out = []
        for (const s of Sources.inputs)
            out.push({ key: "input:" + s.name, mode: "input", input: s.name, label: s.label, detail: s.detail,
                       icon: s.kind === "bluetooth" ? Icons.headphones : Icons.mic, asks: false })
        if (Sources.inputs.length === 0)
            out.push({ key: "input:", mode: "input", input: "", label: qsTr("Microphone"), detail: qsTr("None found yet"), icon: Icons.mic, asks: false })
        out.push({ key: "computer", mode: "computer", input: "", label: qsTr("This computer’s sound"), detail: qsTr("Everything you hear"),
                   icon: Icons.computer, asks: !Recorder.computerSoundAlways })
        out.push({ key: "both", mode: "both", input: "", label: qsTr("Microphone and computer sound"), detail: qsTr("Calls: both sides"),
                   icon: Icons.wave, asks: !Recorder.computerSoundAlways })
        return out
    }
    function levelOf(r) {
        const lv = Sources.levels
        if (r.mode === "input") return r.input !== "" ? (lv[r.input] ?? -90) : -90
        if (r.mode === "computer") return lv["computer"] ?? -90
        const mic = lv[Recorder.input !== "" ? Recorder.input : Sources.defaultInput] ?? -90
        return Math.max(mic, lv["computer"] ?? -90)
    }
    function chosen(r) {
        if (r.mode !== Recorder.mode) return false
        if (r.mode !== "input") return true
        const now = Recorder.input !== "" ? Recorder.input : Sources.defaultInput
        return r.input === now || (r.input === "" && now === "")
    }

    Repeater {
        model: panel.rows
        Rectangle {
            id: row
            required property var modelData
            readonly property bool on: panel.chosen(modelData)
            width: parent.width
            height: Math.max(54, texts.implicitHeight + 22)
            radius: Tokens.r
            color: on ? Tokens.sideAccentSoft : (mouse.containsMouse ? Theme.t.sideHover : "transparent")
            border.width: on && Tokens.mono ? 1 : 0; border.color: Tokens.monoInk
            opacity: panel.busy && !on ? 0.5 : 1
            // The radio
            Rectangle {
                x: 9; y: 14; width: 15; height: 15; radius: 8
                color: row.on ? Tokens.sideAccent : "transparent"
                border.width: row.on ? 0 : 1.5; border.color: Tokens.sideMuted
                Rectangle { anchors.centerIn: parent; width: 5; height: 5; radius: 3; color: Tokens.mono ? Tokens.monoBg : "#FFFFFF"; visible: row.on }
            }
            PathIcon { x: 32; y: 13; size: 16; lineWidth: 1.9; path: row.modelData.icon; color: Tokens.sideText }
            Column {
                id: texts
                x: 55; y: 7; width: parent.width - 55 - (badge.visible ? badge.width + 14 : 10)
                spacing: 0
                Text { width: parent.width; wrapMode: Text.WordWrap; maximumLineCount: 2; elide: Text.ElideRight; text: row.modelData.label; color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: row.on ? Font.DemiBold : Font.Medium }
                Text { width: parent.width; elide: Text.ElideRight; text: row.modelData.detail; color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
            }
            Rectangle {
                id: badge
                visible: row.modelData.asks
                anchors.right: parent.right; anchors.rightMargin: 8
                y: (parent.height - 8 - height) / 2
                width: badgeText.implicitWidth + 12; height: 18
                radius: Tokens.square ? 0 : 4
                color: Tokens.warnSoft
                border.width: Tokens.mono ? 1 : 0; border.color: Tokens.monoInk
                Text { id: badgeText; anchors.centerIn: parent; text: qsTr("Asks the first time"); color: Tokens.warn; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold }
            }
            // Its level, live
            Rectangle {
                x: 32; y: parent.height - 8; width: parent.width - 42; height: 3
                radius: Tokens.square ? 0 : 1.5
                color: Tokens.track
                Rectangle {
                    width: parent.width * Math.max(0, Math.min(1, (panel.levelOf(row.modelData) + 60) / 60))
                    height: parent.height; radius: parent.radius
                    color: Tokens.levelInk
                }
            }
            MouseArea {
                id: mouse
                anchors.fill: parent
                hoverEnabled: true
                enabled: !panel.busy
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (row.modelData.mode === "input") Recorder.input = row.modelData.input
                    Recorder.mode = row.modelData.mode
                }
            }
            Accessible.role: Accessible.RadioButton
            Accessible.name: modelData.label
            Accessible.checked: on
        }
    }

    Item { width: 1; height: 4 }
    Item {
        width: parent.width; height: 20
        Text { text: Recorder.mode === "computer" ? qsTr("Computer sound level") : qsTr("Microphone level"); color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
        Text {
            anchors.right: parent.right
            readonly property real db: Recorder.mode === "computer" ? Recorder.computerGainDb : Recorder.inputGainDb
            text: (db > 0 ? "+" : db < 0 ? "−" : "") + Math.abs(Math.round(db)) + " dB"
            color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    ValueSlider {
        width: parent.width
        from: -20; to: 20; step: 1
        value: Recorder.mode === "computer" ? Recorder.computerGainDb : Recorder.inputGainDb
        name: qsTr("Level")
        onMoved: (v) => { if (Recorder.mode === "computer") Recorder.computerGainDb = v; else Recorder.inputGainDb = v }
    }
    Item { width: 1; height: 6 }
    PanelSwitch { plain: true; label: qsTr("Count down 3 seconds before starting"); checked: Recorder.countdown; onToggled: (on) => Recorder.countdown = on }
    PanelSwitch { plain: true; label: qsTr("Listen in headphones while recording"); checked: Recorder.monitor; onToggled: (on) => Recorder.monitor = on }
    PanelSwitch { plain: true; label: qsTr("Keep recording when the screen locks"); checked: Recorder.keepOnLock; onToggled: (on) => Recorder.keepOnLock = on }
    PanelSwitch {
        visible: Recorder.computerSoundAlways
        plain: true
        label: qsTr("Record the computer’s sound without asking")
        checked: Recorder.computerSoundAlways
        onToggled: (on) => Recorder.computerSoundAlways = on
    }
}
