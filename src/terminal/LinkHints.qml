import QtQuick
import Zirah.Ui
import Zirah.Terminal

// Ctrl+Shift+O (F8): a letter on every link, file, commit and address on the
// screen. Its letter opens it; with Shift it's copied; Esc stops. More than
// 26 get two letters each.
FocusScope {
    id: hints
    property TerminalView view: null
    signal picked(var target, bool copy)
    signal finished()
    readonly property bool mono: Theme.t.style === "mono"
    readonly property bool square: Theme.t.appRadius === 0
    property var targets: []
    property var labels: []
    property string typed: ""
    visible: false

    readonly property string letters: "asdfghjklqwertyuiopzxcvbnm"
    function start() {
        targets = view ? view.linkTargets() : []
        if (targets.length === 0) return false
        const out = []
        if (targets.length <= letters.length) {
            for (let i = 0; i < targets.length; ++i) out.push(letters[i])
        } else {
            for (let i = 0; i < targets.length; ++i) out.push(letters[Math.floor(i / letters.length) % letters.length] + letters[i % letters.length])
        }
        labels = out
        typed = ""
        visible = true
        forceActiveFocus()
        return true
    }
    function stop() { visible = false; typed = ""; finished() }

    Keys.onPressed: (e) => {
        if (e.key === Qt.Key_Escape) { stop(); e.accepted = true; return }
        if (e.key === Qt.Key_Backspace) { typed = typed.slice(0, -1); e.accepted = true; return }
        const ch = (e.text || "").toLowerCase()
        if (ch.length !== 1 || letters.indexOf(ch) < 0) { e.accepted = true; return }
        typed += ch
        const copy = (e.modifiers & Qt.ShiftModifier) !== 0
        let left = 0, last = -1
        for (let i = 0; i < labels.length; ++i) if (labels[i].startsWith(typed)) { ++left; last = i }
        if (left === 0) typed = ""
        else if (left === 1 && labels[last] === typed) { const t = targets[last]; stop(); picked(t, copy) }
        e.accepted = true
    }

    // A soft wash over each target, and its letter at its start
    Repeater {
        model: hints.visible ? hints.targets.length : 0
        Item {
            required property int index
            readonly property var target: hints.targets[index]
            readonly property string label: hints.labels[index] || ""
            readonly property bool live: label.startsWith(hints.typed)
            visible: live
            x: target.x - 2; y: target.y
            width: target.width + 4; height: target.height
            Rectangle {
                anchors.fill: parent
                radius: hints.square ? 0 : 3
                color: hints.mono ? "transparent" : Qt.rgba(0.99, 0.88, 0.28, 0.16)
                border.width: 1
                border.color: hints.mono ? "white" : Qt.rgba(0.99, 0.88, 0.28, 0.55)
            }
            Rectangle {
                x: 0; y: 0
                height: Math.min(18, parent.height); width: Math.max(18, tag.implicitWidth + 8)
                radius: hints.square ? 0 : 4
                color: hints.mono ? "white" : "#FDE047"
                border.width: hints.mono ? 1 : 0
                border.color: "black"
                Text {
                    id: tag
                    anchors.centerIn: parent
                    text: label
                    color: "black"
                    font.family: hints.view ? hints.view.fontFamily : Theme.t.monoFont
                    font.pixelSize: 12; font.weight: Font.ExtraBold
                }
            }
            Accessible.role: Accessible.Link
            Accessible.name: label + ": " + target.text
        }
    }
}
