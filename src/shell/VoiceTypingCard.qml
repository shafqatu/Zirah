import QtQuick
import QtQuick.Window
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Shell

// Voice typing's card (voicetyping.h; canvas "Voice typing & read aloud",
// board "Voice typing in Notes"): beside the pointer while it listens
// ("Listening · English", the language to pick, the sound's bars, how to
// stop), then "Done · 21 words" with Undo, fading 3 s after it stopped.
// It never takes the keyboard: the words go to the text box underneath.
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
    readonly property string state: VoiceTyping.state
    readonly property bool listening: state === "starting" || state === "listening" || state === "finishing"
    readonly property bool done: state === "done"
    // Shown on the screen the pointer is on (the first screen until it's known)
    readonly property point at: VoiceTyping.at
    readonly property bool here: {
        const s = win.screen
        if (!s) return false
        if (at.x === 0 && at.y === 0) return Qt.application.screens.length === 0 || Qt.application.screens[0].name === s.name
        return at.x >= s.virtualX && at.x < s.virtualX + s.width && at.y >= s.virtualY && at.y < s.virtualY + s.height
    }
    readonly property bool shown: state !== "off" && here
    readonly property int pad: 12
    property bool picking: false
    width: 400 + 2 * pad
    height: cardBox.height + (picking ? picker.height + 8 : 0) + 2 * pad

    readonly property color blue: mono ? Theme.c.text : "#2563EB"
    readonly property color green: mono ? Theme.c.text : "#16A34A"
    readonly property color grey: mono ? Theme.c.text : "#64748B"
    readonly property color micBg: done && !VoiceTyping.terminal ? green
                                   : (state === "refused" || state === "needs-model" || state === "error") ? grey : blue
    readonly property bool refused: state === "refused" || state === "needs-model" || state === "error"

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop | Layer.AnchorLeft, -1, Layer.KeyboardNone, "zirah-voice-typing", 0, 0, 0, 0)
        place()
        updateInput()
        presence.ready = true
    }
    // Made at the first voice typing (MainParts.qml), on the screen while up
    Presence { id: presence; window: win; shown: win.shown }
    // Under the pointer, kept on the screen (above it when there's no room below)
    function place() {
        const s = win.screen
        if (!s) return
        let x = at.x - s.virtualX - 40, y = at.y - s.virtualY + 18
        if (at.x === 0 && at.y === 0) { x = (s.width - width) / 2; y = s.height - height - 120 }
        if (y + height > s.height - 8) y = at.y - s.virtualY - height - 12
        x = Math.max(4, Math.min(x, s.width - width - 4))
        y = Math.max(40, Math.min(y, s.height - height - 4))
        Layer.setMargins(win, Math.round(y), 0, 0, Math.round(x))
    }
    function updateInput() {
        if (shown) Layer.setInputRect(win, pad, pad, width - 2 * pad, height - 2 * pad)
        else Layer.setInputRect(win, 0, 0, 1, 1)
    }
    onShownChanged: { if (!shown) picking = false; place(); updateInput(); repaint.kick() }
    onAtChanged: place()
    onHeightChanged: { Qt.callLater(place); Qt.callLater(updateInput) }
    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }
    Connections { target: VoiceTyping; function onChanged() { repaint.kick() } function onWordsChanged() { repaint.kick() } }

    readonly property string head: {
        if (listening) return qsTr("Listening · %1").arg(VoiceTyping.languageName) + (VoiceTyping.rough ? " · " + qsTr("may be rough") : "")
        if (done && VoiceTyping.terminal) return qsTr("Typed into Terminal")
        if (done) return qsTr("Done · %n word(s)", "", VoiceTyping.count)
        if (state === "refused") return VoiceTyping.why === "password" ? qsTr("Not in password boxes")
                                     : VoiceTyping.why === "friend" ? qsTr("Not while a friend is helping")
                                     : qsTr("The microphone is off")
        if (state === "needs-model") return qsTr("Voice typing needs a listening model")
        if (state === "error") return qsTr("Voice typing stopped")
        return ""
    }
    readonly property string sub: {
        if (state === "finishing") return qsTr("Typing the last words…")
        if (listening) {
            const how = Shell.prefs["voice.hold"] === true ? qsTr("Let go of Ctrl to stop")
                      : Shell.prefs["voice.start"] === "key" ? qsTr("Esc to stop") : qsTr("Ctrl Ctrl or Esc to stop")
            return how + " · " + qsTr("pauses put the words in")
        }
        if (done && VoiceTyping.terminal) return qsTr("Zirah never presses Enter here: check it, then press Enter")
        if (done && VoiceTyping.tidying) return qsTr("The professor is tidying it…")
        if (done && VoiceTyping.tidied) return qsTr("The professor tidied it. Undo brings back what you said.")
        if (done) return VoiceTyping.target !== "" ? qsTr("Typed into %1. Undo takes them all out.").arg(VoiceTyping.target)
                                                    : qsTr("Typed. Undo takes them all out.")
        if (state === "refused") return VoiceTyping.why === "password" ? qsTr("Type the password yourself. Nothing was heard.")
                                     : VoiceTyping.why === "friend" ? qsTr("Voice typing waits until the help is over. Nothing was heard.")
                                     : qsTr("Turn it on in Control Panel › Privacy. Nothing was heard.")
        if (state === "needs-model") return qsTr("Download one in Control Panel › Voice typing & reading.")
        if (state === "error") return VoiceTyping.why
        return ""
    }

    Item {
        anchors.fill: parent
        anchors.margins: win.pad
        opacity: win.shown ? 1 : 0
        Behavior on opacity { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.dur } }

        HoverHandler { onHoveredChanged: VoiceTyping.keep(hovered) }

        Glass {
            id: cardBox
            kind: "pop"
            width: parent.width
            height: Math.max(64, col.implicitHeight + 24)
        }

        Column {
            id: col
            x: 14; y: 12
            width: parent.width - 28
            spacing: 8

            Row {
                width: parent.width
                spacing: 12

                // The microphone: blue while listening (with its ring), green when done
                Item {
                    width: 40; height: 40
                    anchors.verticalCenter: parent.verticalCenter
                    Rectangle {
                        id: ring
                        anchors.fill: parent
                        radius: win.square ? 0 : 20
                        color: win.blue
                        visible: win.listening && win.state !== "finishing" && !Theme.reduceMotion
                        opacity: 0
                        SequentialAnimation on scale {
                            running: ring.visible && win.shown; loops: Animation.Infinite
                            NumberAnimation { from: 1; to: 1.7; duration: 1400; easing.type: Easing.OutCubic }
                        }
                        SequentialAnimation on opacity {
                            running: ring.visible && win.shown; loops: Animation.Infinite
                            NumberAnimation { from: 0.55; to: 0; duration: 1400; easing.type: Easing.OutCubic }
                        }
                    }
                    Rectangle {
                        anchors.fill: parent
                        radius: win.square ? 0 : 20
                        color: win.micBg
                        // The microphone (struck through when nothing was heard)
                        Shape {
                            id: micShape
                            anchors.centerIn: parent; width: 18; height: 18
                            preferredRendererType: Shape.CurveRenderer
                            // (a ShapePath has no parent to read: by id)
                            readonly property color ink: win.mono ? Theme.c.bg : "#FFFFFF"
                            ShapePath {
                                strokeColor: "transparent"; fillColor: micShape.ink
                                PathSvg { path: "M6 4.5a3 3 0 0 1 6 0v4a3 3 0 0 1 -6 0z" }
                            }
                            ShapePath {
                                strokeColor: micShape.ink; strokeWidth: 1.7; fillColor: "transparent"
                                capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                                PathSvg { path: win.refused ? "M3.5 8.5a5.5 5.5 0 0 0 11 0M9 14v2.5M2 2l14 14" : "M3.5 8.5a5.5 5.5 0 0 0 11 0M9 14v2.5" }
                            }
                        }
                    }
                }

                Column {
                    width: parent.width - 40 - 12 - (tools.visible ? tools.width + 12 : 0)
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text {
                        width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                        text: win.head
                        color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight
                        visible: text !== ""
                        text: win.sub
                        color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }

                Row {
                    id: tools
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    visible: win.listening || (win.done && !VoiceTyping.terminal && VoiceTyping.canUndo) || win.state === "needs-model" || win.state === "error"
                    // The sound's bars: how loud it hears you
                    Row {
                        visible: win.listening
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 3
                        height: 26
                        Accessible.ignored: true
                        Repeater {
                            model: [10, 20, 26, 14, 8]
                            delegate: Rectangle {
                                required property int modelData
                                required property int index
                                width: 4; radius: win.square ? 0 : 2
                                anchors.verticalCenter: parent.verticalCenter
                                color: index === 4 ? (win.mono ? Theme.c.muted : "#93C5FD") : win.blue
                                height: Math.max(4, modelData * Math.min(1, 0.25 + VoiceTyping.level * (0.6 + (index * 37 % 5) / 10)))
                                Behavior on height { enabled: !Theme.reduceMotion; NumberAnimation { duration: 90 } }
                            }
                        }
                    }
                    CardButton {
                        visible: win.listening && win.state !== "finishing"
                        text: VoiceTyping.languageShort + " ▾"
                        accessibleName: qsTr("Language: %1").arg(VoiceTyping.languageName)
                        tip: accessibleName
                        onClicked: win.picking = !win.picking
                    }
                    CardButton {
                        visible: win.done && !VoiceTyping.terminal && VoiceTyping.canUndo
                        text: qsTr("Undo")
                        onClicked: VoiceTyping.undo()
                    }
                    CardButton {
                        visible: win.state === "needs-model" || win.state === "error"
                        text: qsTr("Settings")
                        onClicked: VoiceTyping.openSettings()
                    }
                }
            }

            // Where the text box can't show the words being said (an app in a
            // box, a virtual machine), they show here, and are pasted at the end
            Text {
                visible: VoiceTyping.cardWords && VoiceTyping.words !== "" && win.listening
                width: parent.width
                wrapMode: Text.Wrap; maximumLineCount: 4; elide: Text.ElideLeft
                text: VoiceTyping.words
                color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(14)
            }
        }

        // The languages to listen for
        Glass {
            id: picker
            visible: win.picking
            kind: "pop"
            y: cardBox.height + 8
            width: parent.width
            height: Math.min(260, list.contentHeight + 12)
            ListView {
                id: list
                anchors.fill: parent; anchors.margins: 6
                clip: true
                model: VoiceTyping.languages
                delegate: Rectangle {
                    required property var modelData
                    width: ListView.view.width; height: 30
                    radius: win.square ? 0 : 6
                    color: pick.containsMouse ? Theme.c.hover : "transparent"
                    Text {
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 20; elide: Text.ElideRight
                        text: modelData.name + (modelData.rough ? "  ·  " + qsTr("may be rough") : "")
                        color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                        font.weight: modelData.code === VoiceTyping.language ? Font.DemiBold : Font.Normal
                    }
                    MouseArea {
                        id: pick
                        anchors.fill: parent; hoverEnabled: true
                        Accessible.role: Accessible.Button; Accessible.name: modelData.name
                        onClicked: { VoiceTyping.setLanguage(modelData.code); win.picking = false }
                    }
                }
            }
        }
    }

    component CardButton: Rectangle {
        id: b
        property string text
        property string accessibleName: text
        property string tip: ""          // after a short hover, for one without words of its own
        signal clicked()
        width: label.implicitWidth + 20; height: 30
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        radius: win.square ? 0 : 8
        color: area.containsMouse ? Theme.c.hover : (win.mono ? Theme.c.bg : Theme.c.fieldBg)
        border.width: win.mono ? 2 : 1
        border.color: win.mono ? Theme.c.text : Theme.c.fieldBorder
        Accessible.role: Accessible.Button
        Accessible.name: accessibleName
        Text {
            id: label
            anchors.centerIn: parent
            text: b.text
            color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
        }
        MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; onClicked: b.clicked() }
        HoverTip { target: b; hovered: area.containsMouse; text: b.tip }
    }
}
