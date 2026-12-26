import QtQuick
import QtQuick.Window
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Shell

// Read aloud's card (readaloud.h; canvas "Voice typing & read aloud", board
// "Read aloud"): bottom centre, above the dock, while it reads: back a
// sentence, pause, next sentence, "Sentence 5 of 7 · about 25 s left" with
// its bar, the speed, Stop; under them the voice and the language found.
// It takes the keyboard only for a moment at Super+R, to read the selection
// (Wayland shows the selection to the window in front only).
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool classic: t.style === "unix" || t.style === "gray"
    readonly property bool square: classic || mono
    readonly property bool dark: t.dark === true
    readonly property string state: ReadAloud.state
    readonly property bool reading: state === "reading" || state === "paused" || state === "starting"
    readonly property bool shown: state !== "off"
    readonly property color violet: mono ? Theme.c.text : "#7C3AED"
    readonly property color soft: mono ? Theme.c.bg : (dark ? Qt.rgba(1, 1, 1, 0.08) : "#F1F5F9")
    readonly property int pad: 12
    property string picking: ""     // "speed" | "voice" | ""
    width: 620 + 2 * pad
    height: cardBox.height + (picking !== "" ? picker.height + 8 : 0) + 2 * pad

    Component.onCompleted: {
        // Above the dock (its tiles and gap), centred, as the screen reader's panel
        Layer.setup(win, Layer.Overlay, Layer.AnchorBottom, -1, Layer.KeyboardNone, "zirah-read-aloud", 0, 0, 84, 0)
        updateInput()
        presence.ready = true
    }
    Presence { id: presence; window: win; shown: win.shown }
    function updateInput() {
        if (shown) Layer.setInputRect(win, pad, picking !== "" ? 0 : pad, width - 2 * pad, height - (picking !== "" ? pad : 2 * pad))
        else Layer.setInputRect(win, 0, 0, 1, 1)
    }
    onShownChanged: { if (!shown) picking = ""; updateInput(); repaint.kick() }
    onHeightChanged: Qt.callLater(updateInput)
    onPickingChanged: Qt.callLater(updateInput)
    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }
    Connections {
        target: ReadAloud
        function onChanged() { repaint.kick() }
        function onProgressChanged() { repaint.kick() }
        // Super+R: the keyboard for a moment, then back to the app
        function onWantKeyboard(want) {
            Layer.setKeyboard(win, want ? Layer.KeyboardExclusive : Layer.KeyboardNone)
            if (want) { takeSoon.restart(); takeLate.restart() }
        }
    }
    onActiveChanged: if (active && win.state === "taking") takeSoon.restart()
    Timer { id: takeSoon; interval: 120; onTriggered: if (win.active) ReadAloud.takeSelection() }
    Timer { id: takeLate; interval: 1200; onTriggered: ReadAloud.takeSelection() }

    function clock(s) {
        if (s < 60) return qsTr("about %n s left", "", Math.max(1, s))
        const m = Math.round(s / 60)
        return qsTr("about %n min left", "", m)
    }
    readonly property string head: {
        if (state === "taking") return qsTr("Reading the selected text…")
        if (state === "nothing") return qsTr("Select some text first, then press Super+R")
        if (state === "no-voice" || state === "error") return ReadAloud.why
        if (state === "starting" && ReadAloud.sentence <= 1) return qsTr("Starting to read…")
        return qsTr("Sentence %1 of %2").arg(ReadAloud.sentence).arg(ReadAloud.sentences) + " · " + clock(ReadAloud.secondsLeft)
    }

    Item {
        anchors.fill: parent
        anchors.margins: win.pad
        opacity: win.shown ? 1 : 0
        Behavior on opacity { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.dur } }

        // The speed or voice list opens above the card
        Glass {
            id: picker
            visible: win.picking !== ""
            kind: "pop"
            x: win.picking === "speed" ? parent.width - 230 : 40
            y: 0
            width: win.picking === "speed" ? 150 : 340
            height: Math.min(240, list.contentHeight + 12)
            ListView {
                id: list
                anchors.fill: parent; anchors.margins: 6
                clip: true
                model: win.picking === "speed" ? ReadAloud.speeds : ReadAloud.voices
                delegate: Rectangle {
                    required property var modelData
                    readonly property bool isSpeed: win.picking === "speed"
                    readonly property string label: isSpeed ? modelData + "×" : modelData.label
                    readonly property bool current: isSpeed ? modelData === ReadAloud.speed : modelData.id === ReadAloud.voice
                    width: ListView.view.width; height: 30
                    radius: win.square ? 0 : 6
                    color: pickArea.containsMouse ? Theme.c.hover : "transparent"
                    Text {
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 20; elide: Text.ElideRight
                        text: parent.label
                        color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                        font.weight: parent.current ? Font.DemiBold : Font.Normal
                    }
                    MouseArea {
                        id: pickArea
                        anchors.fill: parent; hoverEnabled: true
                        Accessible.role: Accessible.Button; Accessible.name: parent.label
                        onClicked: {
                            if (parent.isSpeed) ReadAloud.setSpeed(modelData)
                            else ReadAloud.setVoice(modelData.id)
                            win.picking = ""
                        }
                    }
                }
            }
        }

        Glass {
            id: cardBox
            kind: "pop"
            y: win.picking !== "" ? picker.height + 8 : 0
            width: parent.width
            height: col.implicitHeight + 28
        }

        Column {
            id: col
            x: 18; y: cardBox.y + 14
            width: parent.width - 36
            spacing: 10

            Row {
                width: parent.width
                spacing: 10
                RoundButton {
                    visible: win.reading
                    size: 40
                    accessibleName: qsTr("Back one sentence")
                    path: "M5 4h2.5v16H5zM20 4v16L9 12z"
                    onClicked: ReadAloud.back()
                }
                RoundButton {
                    visible: win.reading
                    size: 48; strong: true
                    accessibleName: win.state === "paused" ? qsTr("Go on reading") : qsTr("Pause")
                    path: win.state === "paused" ? "M8 5v14l11-7z" : "M6.5 5h3.8v14H6.5zM13.7 5h3.8v14h-3.8z"
                    onClicked: ReadAloud.togglePause()
                }
                RoundButton {
                    visible: win.reading
                    size: 40
                    accessibleName: qsTr("Next sentence")
                    path: "M16.5 4H19v16h-2.5zM4 4v16l11-8z"
                    onClicked: ReadAloud.next()
                }
                Column {
                    width: parent.width - (win.reading ? 40 + 48 + 40 + 3 * 10 + 6 : 0) - speedButton.width - stopButton.width - 2 * 10 - (settingsButton.visible ? settingsButton.width + 10 : 0)
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 7
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: win.head
                        color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                    }
                    Rectangle {
                        visible: win.reading
                        width: parent.width; height: 5
                        radius: win.square ? 0 : 3
                        color: win.mono ? Theme.c.bg : (win.dark ? Qt.rgba(1, 1, 1, 0.14) : "#E2E8F0")
                        border.width: win.mono ? 1 : 0; border.color: Theme.c.text
                        Rectangle {
                            width: parent.width * Math.max(0, Math.min(1, ReadAloud.progress)); height: parent.height
                            radius: parent.radius
                            color: win.violet
                            Behavior on width { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.dur } }
                        }
                    }
                }
                CardButton {
                    id: settingsButton
                    visible: win.state === "no-voice" || win.state === "error"
                    text: qsTr("Settings")
                    onClicked: ReadAloud.openSettings()
                }
                CardButton {
                    id: speedButton
                    visible: win.reading
                    width: visible ? implicitWidth : 0
                    text: ReadAloud.speed + "×"
                    accessibleName: qsTr("Speed: %1 times").arg(ReadAloud.speed)
                    tip: accessibleName
                    onClicked: win.picking = win.picking === "speed" ? "" : "speed"
                }
                CardButton {
                    id: stopButton
                    text: "✕"
                    accessibleName: qsTr("Stop reading")
                    tip: accessibleName
                    onClicked: ReadAloud.stop()
                }
            }

            // The voice, and the language it found the text in
            Item {
                visible: win.reading
                width: parent.width; height: 30
                Rectangle {
                    width: parent.width; height: 1
                    color: win.mono ? Theme.c.text : Qt.alpha(Theme.c.text, 0.08)
                }
                Row {
                    y: 8
                    spacing: 8
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Voice")
                        color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                    }
                    CardButton {
                        height: 26
                        text: ReadAloud.voiceLabel + " ▾"
                        accessibleName: qsTr("Voice: %1").arg(ReadAloud.voiceLabel)
                        onClicked: win.picking = win.picking === "voice" ? "" : "voice"
                    }
                }
                Text {
                    anchors.right: parent.right; y: 13
                    text: qsTr("Language found: %1").arg(ReadAloud.languageName)
                    color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                }
            }
        }
    }

    component RoundButton: Rectangle {
        id: rb
        property int size: 40
        property bool strong: false
        property string path
        property string accessibleName
        signal clicked()
        width: size; height: size
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        radius: win.square ? 0 : size / 2
        color: strong ? win.violet : (rbArea.containsMouse ? Theme.c.hover : win.soft)
        border.width: win.mono ? 2 : 0
        border.color: Theme.c.text
        Accessible.role: Accessible.Button
        Accessible.name: accessibleName
        Shape {
            anchors.centerIn: parent
            width: rb.strong ? 18 : 16; height: width
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: "transparent"
                fillColor: rb.strong ? (win.mono ? Theme.c.bg : "#FFFFFF") : Theme.c.text
                scale: Qt.size((rb.strong ? 18 : 16) / 24, (rb.strong ? 18 : 16) / 24)
                PathSvg { path: rb.path }
            }
        }
        MouseArea { id: rbArea; anchors.fill: parent; hoverEnabled: true; onClicked: rb.clicked() }
        HoverTip { target: rb; hovered: rbArea.containsMouse; text: rb.accessibleName }
    }

    component CardButton: Rectangle {
        id: b
        property string text
        property string accessibleName: text
        property string tip: ""          // after a short hover, for one without words of its own
        implicitWidth: label.implicitWidth + 20
        signal clicked()
        width: Math.min(implicitWidth, 300); height: 34
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        radius: win.square ? 0 : 9
        color: area.containsMouse ? Theme.c.hover : (win.mono ? Theme.c.bg : Theme.c.fieldBg)
        border.width: win.mono ? 2 : 1
        border.color: win.mono ? Theme.c.text : Theme.c.fieldBorder
        Accessible.role: Accessible.Button
        Accessible.name: accessibleName
        Text {
            id: label
            anchors.centerIn: parent
            width: Math.min(implicitWidth, b.width - 16); elide: Text.ElideRight
            text: b.text
            color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }
        MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; onClicked: b.clicked() }
        HoverTip { target: b; hovered: area.containsMouse; text: b.tip }
    }
}
