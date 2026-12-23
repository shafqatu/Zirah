import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Workflows
import "Icons.js" as Icons

// Ask me (0.9.7, board "From the keyboard and the terminal"): the small
// window a running workflow opens through its agent (zirah-workflows --ask
// ID). It asks for a line of text, a choice from a list, a pick of what to do
// with text (each with what it gives), or shows what came out. Keys: 1–9 and
// ↑ ↓ to pick, Enter to go on, Esc to stop the run.
Window {
    id: win
    objectName: "ask"
    readonly property var q: Workflows.asking
    readonly property var demo: Workflows.demo
    readonly property bool demoMode: demo.step !== undefined
    readonly property string kind: q.kind || ""
    readonly property var options: q.options || []
    property int at: 0
    property bool done: false
    width: kind === "pick" ? 640 : 500
    height: card.height + 32
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    title: q.title || qsTr("Zirah Workflows")

    Binding { target: Theme; property: "name"; value: win.demoMode ? win.demo.theme : Appearance.theme }
    Binding { target: Theme; property: "night"; value: win.demoMode ? win.demo.dark === true : Appearance.dark }
    Binding { target: Theme; property: "accentOverride"; value: win.demoMode ? "" : Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: win.demoMode ? true : Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: win.demoMode ? "" : Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: win.demoMode ? "" : Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: win.demoMode ? 1.0 : Theme.scaleFor(Appearance.textSize) }
    readonly property var t: Theme.t
    readonly property var c: Theme.c

    function answer(a) { if (done) return; done = true; Workflows.answer(a) }
    function goOn() {
        if (kind === "pick" || kind === "choose") { if (options.length) answer({ choice: options[at].value }) }
        else if (kind === "text") answer({ text: field.text })
        else answer({})
    }
    function stop() { answer({ stopped: true }) }
    Connections { target: Workflows; function onAnswered() { if (!win.demoMode) Qt.quit() } }
    onClosing: (close) => { if (!done && !demoMode) Workflows.answer({ stopped: true }) }
    Component.onCompleted: {
        if (kind === "") { Qt.quit(); return }   // asked already, or not asked at all
        requestActivate()
        if (kind === "text") field.input.forceActiveFocus()
    }

    Shortcut { sequence: "Escape"; onActivated: win.stop() }
    Shortcut { sequences: ["Return", "Enter"]; onActivated: win.goOn() }
    Shortcut { sequence: "Up"; enabled: win.options.length > 0; onActivated: win.at = Math.max(0, win.at - 1) }
    Shortcut { sequence: "Down"; enabled: win.options.length > 0; onActivated: win.at = Math.min(win.options.length - 1, win.at + 1) }
    Repeater {
        model: 9
        delegate: Item {
            required property int index
            Shortcut {
                sequence: String(index + 1)
                enabled: !field.input.activeFocus && index < win.options.length
                onActivated: { win.at = index; win.goOn() }
            }
        }
    }

    // A soft shadow, then the card
    Rectangle {
        x: 16; y: 20
        width: card.width; height: card.height
        radius: card.radius
        color: Tokens.mono ? Tokens.ink : Qt.rgba(0, 0, 0, 0.22)
        visible: !Tokens.classic
    }
    Rectangle {
        id: card
        x: 16; y: 14
        width: parent.width - 32; height: col.height + 32
        radius: Tokens.sheetRadius
        color: Tokens.sheet
        border.width: Tokens.mono ? 2 : 1; border.color: Tokens.mono ? Tokens.ink : win.t.popBorder
        MouseArea { anchors.fill: parent; onPressed: WindowControl.startMove(win) }

        Column {
            id: col
            x: 18; y: 16; width: parent.width - 36
            spacing: 12

            // Which workflow asks, and its keys
            Item {
                width: parent.width; height: 30
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    FxIcon { anchors.verticalCenter: parent.verticalCenter; iconId: "workflows"; size: 28 }
                    Text { textFormat: Text.PlainText; anchors.verticalCenter: parent.verticalCenter; text: win.q.title || ""; color: win.c.text; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold; font.family: win.t.font }
                }
                Row {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    spacing: 4
                    Repeater {
                        model: (win.q.keys || "").split("+").filter((k) => k !== "")
                        delegate: KeyCap { required property string modelData; text: modelData; size: 11 }
                    }
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: win.q.question || ""
                color: win.kind === "show" ? win.c.text : win.c.muted
                font.pixelSize: Theme.fs(win.kind === "show" ? 13.5 : 13); font.weight: win.kind === "show" ? Font.DemiBold : Font.Normal; font.family: win.t.font
            }

            // What it got, one line (a pick of what to do with text)
            Rectangle {
                visible: win.kind === "pick" && (win.q.text || "") !== ""
                width: parent.width; height: 32
                radius: Math.min(win.t.pRadius, 7)
                color: win.c.sBg; border.width: 1; border.color: win.c.sBorder
                Text { textFormat: Text.PlainText; x: 10; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 20; elide: Text.ElideRight; text: (win.q.text || "").replace(/\s+/g, " "); color: win.c.sText; font.pixelSize: Theme.fs(12); font.family: win.t.monoFont }
            }

            // The choices: a list, and for a pick what the one picked gives
            Row {
                visible: win.kind === "pick" || win.kind === "choose"
                width: parent.width
                spacing: 10
                Column {
                    id: list
                    width: win.kind === "pick" ? parent.width * 0.5 : parent.width
                    spacing: 2
                    Repeater {
                        model: win.options
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            readonly property bool on: win.at === index
                            width: list.width; height: (modelData.sub || "") !== "" ? 44 : 34
                            radius: Tokens.square ? 0 : 7
                            color: on ? Tokens.rgba(win.t.accent, Tokens.dark ? 0.25 : 0.1) : hov.containsMouse ? win.c.hover : "transparent"
                            border.width: on && Tokens.mono ? 2 : 0; border.color: Tokens.ink
                            Column {
                                x: 10; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 50
                                Text { textFormat: Text.PlainText; width: parent.width; elide: Text.ElideRight; text: modelData.label; color: win.c.text; font.pixelSize: Theme.fs(13); font.weight: parent.parent.on ? Font.DemiBold : Font.Normal; font.family: win.t.font }
                                Text { textFormat: Text.PlainText; visible: (modelData.sub || "") !== ""; width: parent.width; elide: Text.ElideRight; text: modelData.sub || ""; color: win.c.muted; font.pixelSize: Theme.fs(11); font.family: win.t.font }
                            }
                            KeyCap { visible: index < 9; anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; text: String(index + 1); size: 10.5 }
                            MouseArea { id: hov; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: win.at = parent.index; onDoubleClicked: { win.at = parent.index; win.goOn() } }
                        }
                    }
                }
                Rectangle {
                    visible: win.kind === "pick"
                    width: parent.width - list.width - 10; height: Math.max(list.height, 150)
                    radius: Tokens.square ? 0 : 8
                    color: Tokens.mono ? Tokens.paper : "#111318"
                    border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
                    clip: true
                    Text {
                        x: 12; y: 10; width: parent.width - 24; height: parent.height - 20
                        wrapMode: Text.WrapAnywhere; elide: Text.ElideRight; textFormat: Text.PlainText
                        text: (win.options[win.at] || {}).preview || ""
                        color: Tokens.mono ? Tokens.ink : "#E5E7EB"; font.pixelSize: Theme.fs(11.5); font.family: win.t.monoFont
                    }
                }
            }

            // A line of text
            Field {
                id: field
                visible: win.kind === "text"
                width: parent.width
                text: win.q.answer || ""
                spellcheck: true
                spellField: "workflows/ask"
                spellPlace: qsTr("Zirah Workflows’ Ask for text")
                spellApp: "workflows"
                onAccepted: win.goOn()
            }

            // What came out, to read or copy
            Rectangle {
                visible: win.kind === "show"
                width: parent.width; height: Math.min(300, Math.max(80, shown.contentHeight + 20))
                radius: Tokens.square ? 0 : 8
                color: win.c.sBg; border.width: 1; border.color: win.c.sBorder
                Flickable {
                    anchors.fill: parent; anchors.margins: 10
                    contentHeight: shown.height
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    TextEdit {
                        id: shown
                        width: parent.width
                        readOnly: true; selectByMouse: true
                        wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText
                        text: (win.q.text || "") + ((win.q.files || []).length ? ((win.q.text || "") !== "" ? "\n\n" : "") + win.q.files.join("\n") : "")
                        color: win.c.sText; font.pixelSize: Theme.fs(12.5); font.family: win.t.font
                    }
                }
            }

            // Wait for me: what's waiting
            Column {
                visible: win.kind === "confirm"
                width: parent.width
                spacing: 3
                Repeater {
                    model: (win.q.items || []).slice(0, 6)
                    delegate: Row {
                        required property string modelData
                        spacing: 6
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Icons.file; size: 13; color: win.c.muted }
                        Text { textFormat: Text.PlainText; text: modelData; color: win.c.text; font.pixelSize: Theme.fs(12); font.family: win.t.font }
                    }
                }
                Text { visible: (win.q.count || 0) > 6; text: qsTr("and %1 more").arg(win.q.count - 6); color: win.c.muted; font.pixelSize: Theme.fs(12); font.family: win.t.font }
            }

            // Keys, and the buttons
            Item {
                width: parent.width; height: 30
                Row {
                    visible: win.kind === "pick" || win.kind === "choose"
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 5
                    KeyCap { text: "↑"; size: 10.5 }
                    KeyCap { text: "↓"; size: 10.5 }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("pick"); rightPadding: 8; color: win.c.muted; font.pixelSize: Theme.fs(11.5); font.family: win.t.font }
                    KeyCap { text: qsTr("Enter"); size: 10.5 }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: win.kind === "pick" ? qsTr("use it") : qsTr("go on"); rightPadding: 8; color: win.c.muted; font.pixelSize: Theme.fs(11.5); font.family: win.t.font }
                    KeyCap { text: qsTr("Esc"); size: 10.5 }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("stop"); color: win.c.muted; font.pixelSize: Theme.fs(11.5); font.family: win.t.font }
                }
                Row {
                    visible: win.kind === "text" || win.kind === "show" || win.kind === "confirm"
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    PushButton { visible: win.kind === "show"; text: qsTr("Copy"); onClicked: Workflows.copyText(shown.text) }
                    PushButton { text: win.kind === "show" ? qsTr("Stop the run") : qsTr("Stop"); onClicked: win.stop() }
                    PushButton { primary: true; text: win.kind === "confirm" ? qsTr("Go on") : win.kind === "show" ? qsTr("Done") : qsTr("OK"); onClicked: win.goOn() }
                }
            }
        }
    }
}
