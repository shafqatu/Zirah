import QtQuick
import Zirah.Ui
import Zirah.App

// An answer's words, laid out as the boards show them: paragraphs, numbered
// steps in small purple circles, bullets, and commands in a box with Copy
// (a command is shown as text to copy, never run). A paragraph after the
// last step is quieter, like the boards' closing line. Plain text in, so
// nothing in an answer can draw or link anything else.
Column {
    id: answer
    property string text: ""
    property real fontSize: 13
    spacing: 8

    // **bold**, `code` and *slanted*, after the text is made safe
    function inline(s) {
        let h = s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
        h = h.replace(/\*\*([^*]+)\*\*/g, "<b>$1</b>")
        h = h.replace(/`([^`]+)`/g, "<font face=\"" + Theme.t.monoFont + "\">$1</font>")
        h = h.replace(/(^|[\s(])\*([^*\s][^*]*)\*/g, "$1<i>$2</i>")
        return h
    }
    function parse(text) {
        // A model's thinking, when it shows it, isn't part of the answer
        const clean = text.replace(/<think>[\s\S]*?(<\/think>|$)/g, "").replace(/^\s+/, "")
        const out = []
        let para = [], code = null
        const flush = () => { if (para.length) { out.push({ kind: "p", text: para.join("<br>") }); para = [] } }
        for (const raw of clean.split("\n")) {
            if (code !== null) {
                if (/^\s*```/.test(raw)) { out.push({ kind: "code", text: code.join("\n") }); code = null }
                else code.push(raw)
                continue
            }
            if (/^\s*```/.test(raw)) { flush(); code = []; continue }
            const line = raw.trim()
            if (line === "") { flush(); continue }
            let m = /^(\d{1,2})[.)]\s+(.*)$/.exec(line)
            if (m) { flush(); out.push({ kind: "step", n: m[1], text: inline(m[2]) }); continue }
            m = /^[-*•]\s+(.*)$/.exec(line)
            if (m) { flush(); out.push({ kind: "bullet", text: inline(m[1]) }); continue }
            m = /^#{1,4}\s+(.*)$/.exec(line)
            if (m) { flush(); out.push({ kind: "head", text: inline(m[1]) }); continue }
            para.push(inline(line))
        }
        if (code !== null) out.push({ kind: "code", text: code.join("\n") })
        flush()
        // After the last step, a closing line is quieter
        let lastStep = -1
        for (let i = 0; i < out.length; ++i) if (out[i].kind === "step" || out[i].kind === "bullet") lastStep = i
        for (let i = lastStep + 1; lastStep >= 0 && i < out.length; ++i) if (out[i].kind === "p") out[i].quiet = true
        return out
    }
    // Parsed at most once a frame while words stream in
    property var blocks: []
    property bool dirty: false
    onTextChanged: if (!dirty) { dirty = true; Qt.callLater(() => { dirty = false; blocks = parse(answer.text) }) }
    Component.onCompleted: blocks = parse(text)

    Repeater {
        model: answer.blocks
        delegate: Loader {
            required property var modelData
            width: answer.width
            sourceComponent: modelData.kind === "code" ? codeBlock : (modelData.kind === "step" || modelData.kind === "bullet") ? stepBlock : textBlock
            property var block: modelData
        }
    }

    Component {
        id: textBlock
        Text {
            readonly property var block: parent ? parent.block : ({})
            width: parent ? parent.width : 0
            text: block.text || ""
            textFormat: Text.StyledText
            wrapMode: Text.Wrap
            color: block.quiet ? Look.muted : Look.ink
            lineHeight: 1.18
            font.family: Theme.t.font
            font.pixelSize: Theme.fs(block.kind === "head" ? answer.fontSize + 1 : answer.fontSize)
            font.weight: block.kind === "head" ? Font.DemiBold : Font.Normal
        }
    }
    Component {
        id: stepBlock
        Item {
            id: stepItem
            readonly property var block: parent ? parent.block : ({})
            width: parent ? parent.width : 0
            implicitHeight: Math.max(stepText.implicitHeight, 22)
            Rectangle {
                visible: stepItem.block.kind === "step"
                x: 0; y: 1
                width: 20; height: 20
                radius: Look.square ? 0 : 10
                color: Look.mono ? Look.paper : Look.aiSoft
                border.width: Look.mono ? 1 : 0
                border.color: Look.ink
                Text {
                    anchors.centerIn: parent
                    text: stepItem.block.n || ""
                    color: Look.aiInk
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
                }
            }
            Rectangle {
                visible: stepItem.block.kind === "bullet"
                x: 7; y: 8
                width: 6; height: 6
                radius: Look.square ? 0 : 3
                color: Look.aiMid
            }
            Text {
                id: stepText
                x: 29
                width: parent.width - 29
                text: stepItem.block.text || ""
                textFormat: Text.StyledText
                wrapMode: Text.Wrap
                color: Look.ink
                lineHeight: 1.18
                font.family: Theme.t.font; font.pixelSize: Theme.fs(answer.fontSize)
            }
        }
    }
    Component {
        id: codeBlock
        Rectangle {
            id: codeBox
            readonly property var block: parent ? parent.block : ({})
            width: parent ? parent.width : 0
            implicitHeight: codeText.implicitHeight + 34
            radius: Look.ir
            color: Look.quote
            border.width: 1
            border.color: Look.line
            Text {
                id: codeText
                x: 10; y: 8
                width: parent.width - 20
                text: codeBox.block.text || ""
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                color: Look.ink
                font.family: Theme.t.monoFont; font.pixelSize: Theme.fs(12)
            }
            Row {
                anchors.right: parent.right; anchors.rightMargin: 8
                anchors.bottom: parent.bottom; anchors.bottomMargin: 5
                spacing: 4
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Shown to copy; nothing runs it")
                    color: Look.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
                }
                IconButton {
                    implicitHeight: 22
                    icon: Look.icons.copy; iconSize: 12; label: qsTr("Copy"); tip: qsTr("Copy the command")
                    onClicked: Clipboard.copy(codeBox.block.text || "")
                }
            }
        }
    }
}
