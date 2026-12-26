import QtQuick
import Zirah.Ui
import Zirah.Recorder

// Reduce noise: learned from a quiet moment (found by itself, or the part
// dragged over on the "before" waveform), a strength, a rumble cut, ten
// seconds to hear before and after, how loud the hiss and the voice are
// before and after, then Apply (the old version goes to the Trash).
SidePanel {
    id: panel
    required property var editor
    property string listening: "after"
    signal cancelClicked()
    title: qsTr("Reduce noise")
    footerHeight: 112
    function db(v) { return v <= -89 ? "—" : (v < 0 ? "−" : "") + Math.abs(Math.round(v)) + " dB" }
    // Settings changed: a fresh preview, a moment later
    Timer { id: again; interval: 350; onTriggered: panel.editor.makePreview(panel.editor.previewAt) }
    Connections {
        target: panel.editor
        function onNoiseChanged() { if (panel.visible && panel.editor.previewReady && !RecorderApp.demo.step) again.restart() }
        function onPreviewChanged() { if (panel.visible && panel.editor.previewReady && Player.path.indexOf("/preview-") >= 0) panel.listen(panel.listening) }
    }
    function listen(which) {
        listening = which
        const file = which === "before" ? editor.previewBefore : editor.previewAfter
        if (file !== "" && !RecorderApp.demo.step) Player.open(file, true)
    }

    Text {
        width: parent.width; wrapMode: Text.WordWrap
        lineHeight: 1.2
        text: panel.editor.noiseAt !== ""
              ? (panel.editor.noisePicked ? qsTr("Learned from the part you chose at %1.").arg(panel.editor.noiseAt)
                                          : qsTr("Learned from the quiet moment at %1 (or select a quieter part on the waveform).").arg(panel.editor.noiseAt))
              : qsTr("Looking for a quiet moment to learn the noise from…")
        color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
    }
    Item {
        width: parent.width; height: 28
        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Strength"); color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
        Row {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            Repeater {
                model: [{ id: "light", label: qsTr("Light", "noise removal: a little") }, { id: "medium", label: qsTr("Medium") }, { id: "strong", label: qsTr("Strong") }]
                Chip {
                    required property var modelData
                    text: modelData.label
                    on: panel.editor.noiseStrength === modelData.id
                    onClicked: panel.editor.noiseStrength = modelData.id
                }
            }
        }
    }
    PanelSwitch {
        label: qsTr("Cut rumble"); detail: qsTr("desk thumps, traffic, wind")
        checked: panel.editor.rumbleCut
        onToggled: (on) => panel.editor.rumbleCut = on
    }
    Text { text: qsTr("Listen"); color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
    Segmented {
        width: parent.width
        options: [{ label: qsTr("Before"), value: "before" }, { label: qsTr("After"), value: "after" }]
        current: panel.listening
        enabled: panel.editor.previewReady
        onPicked: (v) => panel.listen(v)
    }
    // Loudness before and after
    Rectangle {
        width: parent.width
        height: table.implicitHeight + 18
        radius: Tokens.r
        color: Tokens.sideCard
        border.width: 1; border.color: Tokens.sideCardBorder
        Column {
            id: table
            x: 10; y: 9; width: parent.width - 20
            spacing: 4
            Repeater {
                model: [
                    { a: qsTr("LOUDNESS"), b: qsTr("BEFORE"), c: qsTr("AFTER"), head: true },
                    { a: qsTr("Hiss and hum"), b: panel.db(panel.editor.noiseBeforeDb), c: panel.db(panel.editor.noiseAfterDb), head: false },
                    { a: qsTr("Voice"), b: panel.db(panel.editor.voiceBeforeDb), c: panel.db(panel.editor.voiceAfterDb), head: false }
                ]
                Item {
                    required property var modelData
                    width: table.width; height: 17
                    readonly property real fs: modelData.head ? 10.5 : 12
                    Text { text: modelData.a; color: modelData.head ? Tokens.sideMuted : Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(parent.fs); font.weight: modelData.head ? Font.Bold : Font.Normal }
                    Text { x: parent.width - 120; width: 56; horizontalAlignment: Text.AlignRight; text: modelData.b; color: modelData.head ? Tokens.sideMuted : Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(parent.fs); font.weight: modelData.head ? Font.Bold : Font.Normal }
                    Text { anchors.right: parent.right; width: 56; horizontalAlignment: Text.AlignRight; text: modelData.c; color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(parent.fs); font.weight: Font.Bold }
                }
            }
        }
    }

    footer: [
        Text {
            width: parent.width; wrapMode: Text.WordWrap
            text: qsTr("A classic noise filter that runs on this computer (no AI, nothing sent anywhere). Applying keeps the old version in the Trash.")
            color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        },
        Row {
            anchors.right: parent.right; anchors.bottom: parent.bottom
            spacing: 8
            FButton {
                id: cancelButton
                text: qsTr("Cancel"); onClicked: panel.cancelClicked()
                HoverHandler { id: cancelButtonHover }
                HoverTip { target: cancelButton; hovered: cancelButtonHover.hovered; text: qsTr("Cancel") + " (Esc)" }
            }
            FButton { text: panel.editor.busy && panel.editor.progress > 0 ? qsTr("Applying… %1%").arg(Math.round(panel.editor.progress * 100)) : qsTr("Apply"); primary: true; enabled: !panel.editor.busy; onClicked: panel.editor.applyNoiseReduction() }
        }
    ]
}
